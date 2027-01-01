/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * RDNA4 PCI probe-only kernel driver.
 *
 * This stage enumerates Navi44/Navi48 functions, validates register BAR
 * metadata, and optionally reads AMD XCC TMR metadata through ACPI. PCI
 * reservation and BAR5 mapping are explicit ioctls, not automatic probe work.
 * It never enables bus mastering, resets hardware, boots firmware, or
 * advertises an accelerant.
 */
#include <SupportDefs.h>
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <ACPI.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <new>
#include <sys/types.h>

#include "device_abi.h"
#include "psp_firmware_handoff.h"
#include "device_probe_info.h"
#include "pci_ids.h"
#include "pci_resources.h"
#include "haiku_xcc_dsm.h"
#include "haiku_rdna4_device.h"
#include "haiku_vram_reservation.h"
#include "owner_lifecycle.h"

using namespace amdgpu_rdna4;

// These kernel team queries are exported by the kernel. Keep the driver
// independent of team.h's unrelated debug/configuration header dependencies.
extern "C" int32 team_get_current_team_id(void);
extern "C" uid_t team_geteuid(int32 team);

static const uint32 kMaxDevices = 8;

struct Rdna4ProbeDevice {
	pci_info pci;
	const Rdna4PciId* pciId;
	Dcn401RegisterBar registerBar;
	bool registerBarValid;
	bool acpiTmrValid;
	XccTmrInfo acpiTmr;
	Rdna4DeviceInfo info;
	void* pspFirmwareBuffer;
	size_t pspFirmwareSize;
	HaikuDcn401VramReservationOps* tmrReservationOps;
	IpDiscoveryInfo discoveryInfo;
	bool discoveryInfoValid;
	HaikuRdna4Device* hardwareOwner;
	uint32 openCount;
	char name[64];
};

static pci_module_info* sPci = NULL;
static acpi_module_info* sAcpi = NULL;
static Rdna4ProbeDevice sDevices[kMaxDevices];
static uint32 sDeviceCount = 0;
static const char* sDeviceNames[kMaxDevices + 1];
static sem_id sFirmwareLock = -1;
static bool sUnloading = false;

int32 api_version = B_CUR_DRIVER_API_VERSION;


static const Rdna4PciId*
FindSupportedDevice(const pci_info& info)
{
	if (info.vendor_id != kAmdPciVendorId
		|| info.class_base != PCI_display
		|| info.class_sub != PCI_vga
		|| (info.header_type & 0x7f) != 0) {
		return NULL;
	}
	return FindRdna4PciId(info.vendor_id, info.device_id);
}


static void
BuildBarResources(const pci_info& info, PciBarResource* bars)
{
	for (uint32 i = 0; i < 6; ++i) {
		const uint8 pciFlags = info.u.h0.base_register_flags[i];
		uint32 flags = (pciFlags & PCI_address_space) != 0
			? PCI_BAR_IO : PCI_BAR_MEMORY;
		if ((pciFlags & PCI_address_space) == 0
			&& (pciFlags & PCI_address_type) == PCI_address_type_64) {
			flags |= PCI_BAR_64BIT;
		}
		if ((pciFlags & PCI_address_prefetchable) != 0)
			flags |= PCI_BAR_PREFETCHABLE;
		bars[i].base = info.u.h0.base_registers[i];
		bars[i].size = info.u.h0.base_register_sizes[i];
		bars[i].flags = flags;
	}
}


static bool
IsProbeDeviceCookie(const Rdna4ProbeDevice* device)
{
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		if (device == &sDevices[i])
			return true;
	}
	return false;
}


static bool
IsPrivilegedCaller()
{
	int32 team = team_get_current_team_id();
	return team >= 0 && team_geteuid(team) == 0;
}


static status_t
DeviceOpen(const char* name, uint32, void** cookie)
{
	if (name == NULL || cookie == NULL)
		return B_BAD_VALUE;
	*cookie = NULL;
	if (!IsPrivilegedCaller())
		return B_NOT_ALLOWED;
	if (sFirmwareLock < B_OK)
		return B_ERROR;
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		if (strcmp(name, sDevices[i].name) != 0)
			continue;
		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading || sDevices[i].openCount != 0) {
			release_sem(sFirmwareLock);
			return B_BUSY;
		}
		sDevices[i].openCount = 1;
		*cookie = &sDevices[i];
		release_sem(sFirmwareLock);
		return B_OK;
	}
	return B_ENTRY_NOT_FOUND;
}


static status_t
DeviceClose(void* cookie)
{
	if (cookie == NULL || sFirmwareLock < B_OK)
		return B_BAD_VALUE;
	Rdna4ProbeDevice* device = (Rdna4ProbeDevice*)cookie;
	if (!IsProbeDeviceCookie(device))
		return B_BAD_VALUE;

	status_t status = acquire_sem(sFirmwareLock);
	if (status != B_OK)
		return status;
	if (device->openCount != 1) {
		release_sem(sFirmwareLock);
		return B_BAD_VALUE;
	}
	device->openCount = 0;
	release_sem(sFirmwareLock);
	return B_OK;
}


static status_t
DeviceFree(void*)
{
	return B_OK;
}


static status_t
DeviceIoctl(void* cookie, uint32 operation, void* buffer, size_t length)
{
	if (cookie == NULL || sFirmwareLock < B_OK)
		return B_BAD_VALUE;

	Rdna4ProbeDevice* device = (Rdna4ProbeDevice*)cookie;
	if (!IsProbeDeviceCookie(device))
		return B_BAD_VALUE;
	// Legacy devfs nodes are normally mode 0666; keep mutations privileged.
	if (operation == RDNA4_IOCTL_SET_PSP_FIRMWARE
		|| operation == RDNA4_IOCTL_CLEAR_PSP_FIRMWARE
		|| operation == RDNA4_IOCTL_ACQUIRE_PCI
		|| operation == RDNA4_IOCTL_RELEASE_PCI
		|| operation == RDNA4_IOCTL_ACQUIRE_DISCOVERY
		|| operation == RDNA4_IOCTL_LOAD_PSP_FIRMWARE) {
		if (!IsPrivilegedCaller())
			return B_NOT_ALLOWED;
	}
	if (operation == RDNA4_IOCTL_GET_DEVICE_INFO) {
		if (buffer == NULL || length < sizeof(Rdna4AbiHeader))
			return B_BAD_VALUE;

		Rdna4AbiHeader requestHeader;
		if (user_memcpy(&requestHeader, buffer, sizeof(requestHeader)) < B_OK)
			return B_BAD_ADDRESS;
		if (ValidateRdna4AbiHeader(&requestHeader, length,
				sizeof(Rdna4DeviceInfo), sizeof(Rdna4DeviceInfo))
				!= Rdna4AbiStatus::Ok) {
			return B_BAD_VALUE;
		}
		if (user_memcpy(buffer, &device->info, sizeof(device->info)) < B_OK)
			return B_BAD_ADDRESS;
		return B_OK;
	}

	if (operation == RDNA4_IOCTL_GET_HARDWARE_STATE) {
		if (buffer == NULL || length < sizeof(Rdna4AbiHeader))
			return B_BAD_VALUE;

		Rdna4AbiHeader requestHeader;
		if (user_memcpy(&requestHeader, buffer, sizeof(requestHeader)) < B_OK)
			return B_BAD_ADDRESS;
		if (ValidateRdna4AbiHeader(&requestHeader, length,
				sizeof(Rdna4HardwareState), sizeof(Rdna4HardwareState))
				!= Rdna4AbiStatus::Ok) {
			return B_BAD_VALUE;
		}

		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading || device->hardwareOwner == NULL) {
			release_sem(sFirmwareLock);
			return sUnloading ? B_BUSY : B_NO_INIT;
		}

		Rdna4HardwareState state = {};
		state.header.magic = RDNA4_ABI_MAGIC;
		state.header.struct_size = sizeof(state);
		state.header.major_version = RDNA4_ABI_MAJOR;
		state.header.minor_version = RDNA4_ABI_MINOR;
		if (device->hardwareOwner->IsPciReserved())
			state.flags |= RDNA4_HW_STATE_PCI_RESERVED;
		if (device->hardwareOwner->MmioBase() != NULL)
			state.flags |= RDNA4_HW_STATE_MMIO_MAPPED;
		if (device->hardwareOwner->HasPendingCleanup())
			state.flags |= RDNA4_HW_STATE_CLEANUP_REQUIRED;
		if (device->discoveryInfoValid)
			state.flags |= RDNA4_HW_STATE_DISCOVERY_READY;
		if (device->hardwareOwner->PspFirmwareBundle() != NULL)
			state.flags |= RDNA4_HW_STATE_PSP_FIRMWARE_LOADED;
		release_sem(sFirmwareLock);

		return user_memcpy(buffer, &state, sizeof(state)) < B_OK
			? B_BAD_ADDRESS : B_OK;
	}

	if (operation == RDNA4_IOCTL_READ_TMR_SNAPSHOT) {
		if (buffer == NULL || length < sizeof(Rdna4AbiHeader))
			return B_BAD_VALUE;

		Rdna4AbiHeader requestHeader;
		if (user_memcpy(&requestHeader, buffer, sizeof(requestHeader)) < B_OK)
			return B_BAD_ADDRESS;
		if (ValidateRdna4AbiHeader(&requestHeader, length,
				sizeof(Rdna4TmrSnapshot), sizeof(Rdna4TmrSnapshot))
				!= Rdna4AbiStatus::Ok) {
			return B_BAD_VALUE;
		}

		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading || device->hardwareOwner == NULL) {
			release_sem(sFirmwareLock);
			return sUnloading ? B_BUSY : B_NO_INIT;
		}
		// The DCN401 register path is enabled only for IDs explicitly marked
		// display-qualified. ASIC-family matches alone are not authorization;
		// Navi48 AI PRO and Navi44 remain probe-only pending board validation.
		if (!IsRdna4DisplayQualified(device->pciId)) {
			release_sem(sFirmwareLock);
			return B_NOT_SUPPORTED;
		}
		if (!device->hardwareOwner->IsPciAcquired()) {
			release_sem(sFirmwareLock);
			return B_NOT_ALLOWED;
		}

		Dcn401DiscoveryTmrSnapshot snapshot = {};
		// VF-specific discovery is not enabled in the current PCI ID table.
		Dcn401DiscoveryRegisterStatus readStatus
			= device->hardwareOwner->ReadTmrSnapshot(false, &snapshot);
		if (readStatus != Dcn401DiscoveryRegisterStatus::Ok) {
			release_sem(sFirmwareLock);
			if (readStatus == Dcn401DiscoveryRegisterStatus::InvalidArgument)
				return B_BAD_VALUE;
			if (readStatus == Dcn401DiscoveryRegisterStatus::InvalidVramSize)
				return B_BAD_DATA;
			return B_ERROR;
		}

		Rdna4TmrSnapshot result = {};
		result.header.magic = RDNA4_ABI_MAGIC;
		result.header.struct_size = sizeof(result);
		result.header.major_version = RDNA4_ABI_MAJOR;
		result.header.minor_version = RDNA4_ABI_MINOR;
		if (snapshot.ifwiReady)
			result.flags |= RDNA4_TMR_SNAPSHOT_IFWI_READY;
		result.vram_size_bytes = snapshot.vramSizeBytes;
		result.scratch_size = snapshot.scratchSize;
		result.scratch_offset_low = snapshot.scratchOffsetLow;
		result.scratch_offset_high = snapshot.scratchOffsetHigh;
		release_sem(sFirmwareLock);

		return user_memcpy(buffer, &result, sizeof(result)) < B_OK
			? B_BAD_ADDRESS : B_OK;
	}

	if (operation == RDNA4_IOCTL_ACQUIRE_DISCOVERY) {
		if (buffer != NULL || length != 0)
			return B_BAD_VALUE;
		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading)
			status = B_BUSY;
		else if (device->hardwareOwner == NULL
			|| !device->hardwareOwner->IsPciAcquired())
			status = B_NOT_ALLOWED;
		else if (!IsRdna4DisplayQualified(device->pciId))
			status = B_NOT_SUPPORTED;
		else if (device->discoveryInfoValid)
			status = B_BUSY;
		else {
			Dcn401DiscoveryTmrSnapshot snapshot = {};
			Dcn401DiscoveryRegisterStatus readStatus
				= device->hardwareOwner->ReadTmrSnapshot(false, &snapshot);
			if (readStatus != Dcn401DiscoveryRegisterStatus::Ok)
				status = B_ERROR;
			else if (!snapshot.ifwiReady)
				status = B_NOT_ALLOWED;
			else {
				if (device->tmrReservationOps == NULL) {
					device->tmrReservationOps
						= new(std::nothrow) HaikuDcn401VramReservationOps();
					if (device->tmrReservationOps == NULL)
						status = B_NO_MEMORY;
					else {
						status = device->tmrReservationOps->Initialize(
							snapshot.vramSizeBytes);
						if (status != B_OK) {
							delete device->tmrReservationOps;
							device->tmrReservationOps = NULL;
						}
					}
				} else if (!device->tmrReservationOps->IsInitialized()) {
					status = device->tmrReservationOps->Initialize(
						snapshot.vramSizeBytes);
				} else {
					status = B_OK;
				}

				if (status == B_OK) {
					uint8_t* discoveryBuffer = static_cast<uint8_t*>(
						malloc(kDiscoveryTmrSize));
					if (discoveryBuffer == NULL)
						status = B_NO_MEMORY;
					else {
						IpDiscoveryInfo discoveryInfo = {};
						status = device->hardwareOwner->AcquireDiscoveryTable(
							false, device->acpiTmrValid,
							device->acpiTmr.base, device->acpiTmr.size,
							device->tmrReservationOps, discoveryBuffer,
							kDiscoveryTmrSize, &discoveryInfo);
						free(discoveryBuffer);
						if (status == B_OK) {
							device->discoveryInfo = discoveryInfo;
							device->discoveryInfoValid = true;
						}
					}
				}
			}
		}
		release_sem(sFirmwareLock);
		return status;
	}

	if (operation == RDNA4_IOCTL_LOAD_PSP_FIRMWARE) {
		if (buffer == NULL || length < sizeof(Rdna4AbiHeader))
			return B_BAD_VALUE;
		Rdna4AbiHeader requestHeader;
		if (user_memcpy(&requestHeader, buffer, sizeof(requestHeader)) < B_OK)
			return B_BAD_ADDRESS;
		if (ValidateRdna4AbiHeader(&requestHeader, length,
				sizeof(Rdna4PspFirmwareRequest),
				sizeof(Rdna4PspFirmwareRequest))
				!= Rdna4AbiStatus::Ok) {
			return B_BAD_VALUE;
		}
		Rdna4PspFirmwareRequest request = {};
		if (user_memcpy(&request, buffer, sizeof(request)) < B_OK)
			return B_BAD_ADDRESS;
		if (request.header.flags != 0 || request.die_id > 0xff
			|| request.mp0_instance > 0xff || request.reserved[0] != 0
			|| request.reserved[1] != 0) {
			return B_BAD_VALUE;
		}
		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading)
			status = B_BUSY;
		else if (device->hardwareOwner == NULL
			|| !device->discoveryInfoValid)
			status = B_NOT_ALLOWED;
		else {
			status = device->hardwareOwner->AcquirePspFirmwareFromSystem(
				device->discoveryInfo, (uint8_t)request.die_id,
				(uint8_t)request.mp0_instance);
		}
		release_sem(sFirmwareLock);
		return status;
	}

	if (operation == RDNA4_IOCTL_ACQUIRE_PCI) {
		if (buffer != NULL || length != 0)
			return B_BAD_VALUE;
		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading)
			status = B_BUSY;
		else if (sPci == NULL || device->hardwareOwner == NULL)
			status = B_NO_INIT;
		else if (!IsRdna4DisplayQualified(device->pciId))
			status = B_NOT_SUPPORTED;
		else if (!device->registerBarValid)
			status = B_NOT_SUPPORTED;
		else {
			// This reserves the function and maps BAR5. It deliberately does
			// not enable PCI bus mastering or start PSP/display firmware.
			status = device->hardwareOwner->AcquirePci(sPci, device->pci,
				device->registerBar);
		}
		release_sem(sFirmwareLock);
		return status;
	}

	if (operation == RDNA4_IOCTL_RELEASE_PCI) {
		if (buffer != NULL || length != 0)
			return B_BAD_VALUE;
		status_t status = acquire_sem(sFirmwareLock);
		if (status != B_OK)
			return status;
		if (sUnloading)
			status = B_BUSY;
		else if (device->hardwareOwner == NULL)
			status = B_NO_INIT;
		else {
			status = device->hardwareOwner->Shutdown();
			if (status == B_OK
				&& device->hardwareOwner->HasPendingCleanup()) {
				status = B_BUSY;
			}
			if (status == B_OK) {
				delete device->tmrReservationOps;
				device->tmrReservationOps = NULL;
				device->discoveryInfo = {};
				device->discoveryInfoValid = false;
			}
		}
		release_sem(sFirmwareLock);
		return status;
	}

	if (operation == RDNA4_IOCTL_SET_PSP_FIRMWARE) {
		if (buffer == NULL
			|| length < sizeof(amd::rdna4::PspFirmwareHandoffRequest)
			|| length > amd::rdna4::kPspFirmwareHandoffMaxRequestSize) {
			return B_BAD_VALUE;
		}

		// Copy the complete flat request before parsing it. No user pointer is
		// retained and no validation is performed against mutable user memory.
		void* staged = malloc(length);
		if (staged == NULL)
			return B_NO_MEMORY;
		if (user_memcpy(staged, buffer, length) < B_OK) {
			free(staged);
			return B_BAD_ADDRESS;
		}

		amd::rdna4::PspFirmwareHandoffView view;
		if (amd::rdna4::ValidatePspFirmwareHandoff(staged, length, &view)
				!= amd::rdna4::PspFirmwareHandoffStatus::Ok) {
			free(staged);
			return B_BAD_DATA;
		}

		status_t lockStatus = acquire_sem(sFirmwareLock);
		if (lockStatus != B_OK) {
			free(staged);
			return lockStatus;
		}
		void* oldBuffer = device->pspFirmwareBuffer;
		device->pspFirmwareBuffer = staged;
		device->pspFirmwareSize = length;
		release_sem(sFirmwareLock);
		free(oldBuffer);
		return B_OK;
	}

	if (operation == RDNA4_IOCTL_CLEAR_PSP_FIRMWARE) {
		if (buffer != NULL || length != 0)
			return B_BAD_VALUE;
		status_t lockStatus = acquire_sem(sFirmwareLock);
		if (lockStatus != B_OK)
			return lockStatus;
		void* oldBuffer = device->pspFirmwareBuffer;
		device->pspFirmwareBuffer = NULL;
		device->pspFirmwareSize = 0;
		release_sem(sFirmwareLock);
		free(oldBuffer);
		return B_OK;
	}

	return B_DEV_INVALID_IOCTL;
}


static status_t
DeviceRead(void*, off_t, void*, size_t* length)
{
	if (length != NULL)
		*length = 0;
	return B_NOT_ALLOWED;
}


static status_t
DeviceWrite(void*, off_t, const void*, size_t* length)
{
	if (length != NULL)
		*length = 0;
	return B_NOT_ALLOWED;
}


static device_hooks sDeviceHooks = {
	DeviceOpen,
	DeviceClose,
	DeviceFree,
	DeviceIoctl,
	DeviceRead,
	DeviceWrite,
	NULL,
	NULL,
	NULL,
	NULL
};


extern "C" status_t
init_hardware(void)
{
	pci_module_info* pci = NULL;
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&pci);
	if (status != B_OK)
		return status;

	bool found = false;
	pci_info info;
	for (long index = 0; pci->get_nth_pci_info(index, &info) == B_OK;
			++index) {
		if (FindSupportedDevice(info) != NULL) {
			found = true;
			break;
		}
	}
	put_module(B_PCI_MODULE_NAME);
	return found ? B_OK : B_ENTRY_NOT_FOUND;
}


extern "C" status_t
init_driver(void)
{
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&sPci);
	if (status != B_OK)
		return status;

	// ACPI metadata is optional. Querying the AMD XCC _DSM is read-only;
	// system-memory TMR mapping remains disabled until the kernel can prove
	// that firmware reserved the returned physical range.
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&sAcpi) != B_OK)
		sAcpi = NULL;

	sFirmwareLock = create_sem(1, "rdna4 PSP firmware staging");
	if (sFirmwareLock < B_OK) {
		if (sAcpi != NULL) {
			put_module(B_ACPI_MODULE_NAME);
			sAcpi = NULL;
		}
		put_module(B_PCI_MODULE_NAME);
		sPci = NULL;
		return (status_t)sFirmwareLock;
	}

	memset(sDevices, 0, sizeof(sDevices));
	sDeviceCount = 0;
	sUnloading = false;
	pci_info info;
	for (long index = 0; sDeviceCount < kMaxDevices
			&& sPci->get_nth_pci_info(index, &info) == B_OK; ++index) {
		const Rdna4PciId* pciId = FindSupportedDevice(info);
		if (pciId == NULL)
			continue;

		Rdna4ProbeDevice& device = sDevices[sDeviceCount];
		device.pspFirmwareBuffer = NULL;
		device.pspFirmwareSize = 0;
		device.tmrReservationOps = NULL;
		device.discoveryInfo = {};
		device.discoveryInfoValid = false;
		device.openCount = 0;
		device.pci = info;
		device.pciId = pciId;
		device.acpiTmrValid = false;
		device.acpiTmr = {};
		if (sAcpi != NULL && QueryXccTmr(sAcpi, 0, info.bus,
				info.device, info.function, &device.acpiTmr) == B_OK) {
			device.acpiTmrValid = true;
			printf("amdgpu_rdna4: XCC ACPI TMR for %02x:%02x.%x: base=%llx size=%llx\\n",
				info.bus, info.device, info.function,
				(unsigned long long)device.acpiTmr.base,
				(unsigned long long)device.acpiTmr.size);
		}

		PciBarResource bars[6] = {};
		BuildBarResources(info, bars);
		device.registerBarValid = GetDcn401RegisterBar(bars, 6,
			&device.registerBar) == PciResourceStatus::Ok;
		if (BuildRdna4ProbeDeviceInfo(info.vendor_id, info.device_id,
				info.u.h0.subsystem_vendor_id, info.u.h0.subsystem_id,
				device.registerBarValid, &device.info)
				!= DeviceProbeInfoStatus::Ok) {
			continue;
		}

		// Keep one stable composition root per discovered PCI function.
		// It remains separate from the open cookie and is not activated here.
		device.hardwareOwner = new(std::nothrow) HaikuRdna4Device();
		if (device.hardwareOwner == NULL)
			continue;

		snprintf(device.name, sizeof(device.name),
			"graphics/amdgpu_rdna4_probe_%02x%02x%02x",
			info.bus, info.device, info.function);
		sDeviceNames[sDeviceCount] = device.name;
		++sDeviceCount;
	}
	sDeviceNames[sDeviceCount] = NULL;

	if (sDeviceCount == 0) {
		delete_sem(sFirmwareLock);
		sFirmwareLock = -1;
		if (sAcpi != NULL) {
			put_module(B_ACPI_MODULE_NAME);
			sAcpi = NULL;
		}
		put_module(B_PCI_MODULE_NAME);
		sPci = NULL;
		return B_ENTRY_NOT_FOUND;
	}
	return B_OK;
}


extern "C" status_t
prepare_unload(void)
{
	if (sFirmwareLock < B_OK)
		return B_NO_INIT;

	status_t status = acquire_sem(sFirmwareLock);
	if (status != B_OK)
		return status;

	// No open cookie may outlive the driver image.
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		if (sDevices[i].openCount != 0) {
			release_sem(sFirmwareLock);
			return B_BUSY;
		}
	}

	// Every per-function owner must finish teardown before uninit_driver()
	// is allowed to destroy its stable storage.
	status = ShutdownLegacyDriverOwners(B_OK, B_BUSY, sDeviceCount,
		[](size_t index) -> HaikuRdna4Device* {
			return sDevices[index].hardwareOwner;
		});
	if (status != B_OK) {
		release_sem(sFirmwareLock);
		return status;
	}

	// Block new opens between successful preflight and uninit_driver().
	sUnloading = true;
	release_sem(sFirmwareLock);
	return B_OK;
}


extern "C" void
uninit_driver(void)
{
	sUnloading = true;
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		free(sDevices[i].pspFirmwareBuffer);
		sDevices[i].pspFirmwareBuffer = NULL;
		sDevices[i].pspFirmwareSize = 0;
		delete sDevices[i].hardwareOwner;
		sDevices[i].hardwareOwner = NULL;
		delete sDevices[i].tmrReservationOps;
		sDevices[i].tmrReservationOps = NULL;
		sDevices[i].discoveryInfo = {};
		sDevices[i].discoveryInfoValid = false;
	}
	sDeviceCount = 0;
	sDeviceNames[0] = NULL;
	if (sFirmwareLock >= B_OK) {
		delete_sem(sFirmwareLock);
		sFirmwareLock = -1;
	}
	if (sAcpi != NULL) {
		put_module(B_ACPI_MODULE_NAME);
		sAcpi = NULL;
	}
	if (sPci != NULL) {
		put_module(B_PCI_MODULE_NAME);
		sPci = NULL;
	}
}


extern "C" const char**
publish_devices(void)
{
	return sDeviceNames;
}


extern "C" device_hooks*
find_device(const char* name)
{
	if (name == NULL)
		return NULL;
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		if (strcmp(name, sDevices[i].name) == 0)
			return &sDeviceHooks;
	}
	return NULL;
}
