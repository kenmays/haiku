/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * RDNA4 PCI probe-only kernel driver.
 *
 * This stage enumerates Navi44/Navi48 functions and validates the register
 * BAR metadata. It intentionally does not reserve the GPU, map MMIO, enable
 * bus mastering, reset hardware, load firmware or advertise an accelerant.
 */
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <SupportDefs.h>

#include <stdio.h>
#include <string.h>

#include "device_abi.h"
#include "pci_ids.h"
#include "pci_resources.h"

using namespace amdgpu_rdna4;

static const uint32 kMaxDevices = 8;

struct Rdna4ProbeDevice {
	pci_info pci;
	const Rdna4PciId* pciId;
	Dcn401RegisterBar registerBar;
	bool registerBarValid;
	Rdna4DeviceInfo info;
	char name[64];
};

static pci_module_info* sPci = NULL;
static Rdna4ProbeDevice sDevices[kMaxDevices];
static uint32 sDeviceCount = 0;
static const char* sDeviceNames[kMaxDevices + 1];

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


static void
InitializeDeviceInfo(Rdna4ProbeDevice& device)
{
	Rdna4DeviceInfo& info = device.info;
	memset(&info, 0, sizeof(info));
	info.header.magic = RDNA4_ABI_MAGIC;
	info.header.struct_size = sizeof(info);
	info.header.major_version = RDNA4_ABI_MAJOR;
	info.header.minor_version = RDNA4_ABI_MINOR;
	info.header.flags = RDNA4_ABI_FLAG_PROBE_ONLY;
	if (device.registerBarValid)
		info.header.flags |= RDNA4_ABI_FLAG_REGISTER_BAR_VALID;

	info.pci_vendor_id = device.pci.vendor_id;
	info.pci_device_id = device.pci.device_id;
	info.pci_subsystem_vendor_id = device.pci.u.h0.subsystem_vendor_id;
	info.pci_subsystem_device_id = device.pci.u.h0.subsystem_id;
	info.asic_family = device.pciId->asic == Rdna4PciAsic::Navi48
		? RDNA4_ASIC_NAVI48 : RDNA4_ASIC_NAVI44;
	info.gfx_ip_version = device.pciId->asic == Rdna4PciAsic::Navi48
		? 0x1201 : 0x1200;
	// Display IP version, VRAM size, heads and capabilities remain unknown
	// until IP discovery and hardware initialization have completed.
}


static status_t
DeviceOpen(const char* name, uint32, void** cookie)
{
	if (name == NULL || cookie == NULL)
		return B_BAD_VALUE;
	for (uint32 i = 0; i < sDeviceCount; ++i) {
		if (strcmp(name, sDevices[i].name) == 0) {
			*cookie = &sDevices[i];
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


static status_t
DeviceClose(void*)
{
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
	if (cookie == NULL)
		return B_BAD_VALUE;
	if (operation != RDNA4_IOCTL_GET_DEVICE_INFO)
		return B_DEV_INVALID_IOCTL;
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

	const Rdna4ProbeDevice* device = (const Rdna4ProbeDevice*)cookie;
	if (user_memcpy(buffer, &device->info, sizeof(device->info)) < B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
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

	memset(sDevices, 0, sizeof(sDevices));
	sDeviceCount = 0;
	pci_info info;
	for (long index = 0; sDeviceCount < kMaxDevices
			&& sPci->get_nth_pci_info(index, &info) == B_OK; ++index) {
		const Rdna4PciId* pciId = FindSupportedDevice(info);
		if (pciId == NULL)
			continue;

		Rdna4ProbeDevice& device = sDevices[sDeviceCount];
		device.pci = info;
		device.pciId = pciId;

		PciBarResource bars[6] = {};
		BuildBarResources(info, bars);
		device.registerBarValid = GetDcn401RegisterBar(bars, 6,
			&device.registerBar) == PciResourceStatus::Ok;
		InitializeDeviceInfo(device);

		snprintf(device.name, sizeof(device.name),
			"graphics/amdgpu_rdna4_probe_%02x%02x%02x",
			info.bus, info.device, info.function);
		sDeviceNames[sDeviceCount] = device.name;
		++sDeviceCount;
	}
	sDeviceNames[sDeviceCount] = NULL;

	if (sDeviceCount == 0) {
		put_module(B_PCI_MODULE_NAME);
		sPci = NULL;
		return B_ENTRY_NOT_FOUND;
	}
	return B_OK;
}


extern "C" void
uninit_driver(void)
{
	sDeviceCount = 0;
	sDeviceNames[0] = NULL;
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
