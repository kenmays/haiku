#include "haiku_pci_device.h"

#include <string.h>

namespace amdgpu_rdna4 {

HaikuDcn401DeviceLease::HaikuDcn401DeviceLease()
	:
	fPci(nullptr),
	fMappedArea(-1),
	fMmioBase(nullptr),
	fVbiosArea(-1),
	fVbiosBytes(nullptr),
	fVbiosSize(0),
	fReserved(false),
	fCommandSaved(false),
	fMemoryDecodeChanged(false),
	fBusMasteringChanged(false),
	fOriginalCommand(0)
{
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fRegisterBar, 0, sizeof(fRegisterBar));
}


HaikuDcn401DeviceLease::~HaikuDcn401DeviceLease()
{
	// Release() can fail while unmapping BAR5, restoring PCI command state,
	// or dropping the reservation. The reservation cookie is this object's
	// address, so destroying a dirty lease would leave device-manager state
	// referring to a dead object. Require the owner to complete Release()
	// explicitly; never hide a teardown failure in a destructor.
	if (HasPendingCleanup())
		panic("amdgpu_rdna4: destroying device lease with pending PCI cleanup");
}


status_t
HaikuDcn401DeviceLease::Acquire(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar)
{
	// A previous failed Release() may have left command-register state
	// pending even after the mapping or reservation was already dropped.
	// Do not overwrite that cleanup state with a new acquisition.
	if (HasPendingCleanup())
		return B_BUSY;
	if (pci == nullptr || pci->reserve_device == nullptr
		|| pci->unreserve_device == nullptr
		|| pci->read_pci_config == nullptr
		|| pci->write_pci_config == nullptr || registerBar.barIndex != 5) {
		return B_BAD_VALUE;
	}

	status_t status = pci->reserve_device(info.bus, info.device,
		info.function, "amdgpu_rdna4", this);
	if (status != B_OK)
		return status;

	fPci = pci;
	fInfo = info;
	fRegisterBar = registerBar;
	fReserved = true;

	// reserve_device grants exclusive driver ownership but does not guarantee
	// that PCI memory decoding is enabled. Save and restore the original
	// command register; do not enable bus mastering until DMA is implemented.
	const uint32 command = pci->read_pci_config(info.bus, info.device,
		info.function, PCI_command, 2);
	if (command == 0xffffffff) {
		status_t cleanupStatus = Release();
		return cleanupStatus != B_OK ? cleanupStatus : B_ERROR;
	}
	fOriginalCommand = (uint16)(command & 0xffff);
	fCommandSaved = true;

	// Acquire the device with DMA disabled, even if firmware left bus
	// mastering on. The original bit is restored by Release() after engines
	// and DMA-visible allocations have been shut down.
	status = SetBusMastering(false);
	if (status != B_OK) {
		status_t cleanupStatus = Release();
		return cleanupStatus != B_OK ? cleanupStatus : status;
	}

	if ((fOriginalCommand & PCI_command_memory) == 0) {
		const uint32 currentCommand = pci->read_pci_config(info.bus,
			info.device, info.function, PCI_command, 2);
		if (currentCommand == 0xffffffff) {
			status_t cleanupStatus = Release();
			return cleanupStatus != B_OK ? cleanupStatus : B_ERROR;
		}
		fMemoryDecodeChanged = true;
		pci->write_pci_config(info.bus, info.device, info.function,
			PCI_command, 2, (currentCommand & 0xffff)
				| PCI_command_memory);
		const uint32 updatedCommand = pci->read_pci_config(info.bus,
			info.device, info.function, PCI_command, 2);
		if (updatedCommand == 0xffffffff
			|| (updatedCommand & PCI_command_memory) == 0) {
			status_t cleanupStatus = Release();
			return cleanupStatus != B_OK ? cleanupStatus : B_ERROR;
		}
	}

	status = MapDcn401RegisterBar(fRegisterBar, &fMappedArea, &fMmioBase);
	if (status != B_OK) {
		// Release the PCI reservation if mapping failed. If unreserve fails,
		// retain the lease state so the caller can retry Release().
		status_t cleanupStatus = Release();
		return cleanupStatus != B_OK ? cleanupStatus : status;
	}
	return B_OK;
}


status_t
HaikuDcn401DeviceLease::EnableBusMastering()
{
	return SetBusMastering(true);
}


status_t
HaikuDcn401DeviceLease::DisableBusMastering()
{
	return SetBusMastering(false);
}


status_t
HaikuDcn401DeviceLease::SetBusMastering(bool enabled)
{
	if (!fReserved || !fCommandSaved || fPci == nullptr
		|| fPci->read_pci_config == nullptr
		|| fPci->write_pci_config == nullptr) {
		return B_NOT_ALLOWED;
	}

	const uint32 current = fPci->read_pci_config(fInfo.bus, fInfo.device,
		fInfo.function, PCI_command, 2);
	if (current == 0xffffffff)
		return B_ERROR;

	const uint16 currentCommand = (uint16)(current & 0xffff);
	const uint16 updatedCommand = enabled
		? currentCommand | PCI_command_master
		: currentCommand & ~PCI_command_master;
	fBusMasteringChanged
		= ((updatedCommand & PCI_command_master)
			!= (fOriginalCommand & PCI_command_master));
	if (updatedCommand != currentCommand) {
		// Mark the state dirty before the write: a failed readback does not
		// prove that the configuration write failed, so Release() must retry.
		fPci->write_pci_config(fInfo.bus, fInfo.device, fInfo.function,
			PCI_command, 2, updatedCommand);
		const uint32 verified = fPci->read_pci_config(fInfo.bus,
			fInfo.device, fInfo.function, PCI_command, 2);
		if (verified == 0xffffffff
			|| ((verified & PCI_command_master) != 0) != enabled) {
			return B_ERROR;
		}
	}
	return B_OK;
}


status_t
HaikuDcn401DeviceLease::Release()
{
	// Restore DMA permission before tearing down BAR mappings. The caller
	// must first stop PSP/GPU engines and release their DMA-visible buffers.
	if (fCommandSaved && fBusMasteringChanged) {
		if (fPci == nullptr || fPci->read_pci_config == nullptr
			|| fPci->write_pci_config == nullptr) {
			return B_ERROR;
		}
		const uint32 current = fPci->read_pci_config(fInfo.bus,
			fInfo.device, fInfo.function, PCI_command, 2);
		if (current == 0xffffffff)
			return B_ERROR;
		const uint16 currentCommand = (uint16)(current & 0xffff);
		const uint16 restoreCommand = (currentCommand
			& ~PCI_command_master)
			| (fOriginalCommand & PCI_command_master);
		fPci->write_pci_config(fInfo.bus, fInfo.device, fInfo.function,
			PCI_command, 2, restoreCommand);
		const uint32 verified = fPci->read_pci_config(fInfo.bus,
			fInfo.device, fInfo.function, PCI_command, 2);
		if (verified == 0xffffffff
			|| (verified & PCI_command_master)
			!= (fOriginalCommand & PCI_command_master)) {
			return B_ERROR;
		}
		fBusMasteringChanged = false;
	}

	if (fVbiosArea >= B_OK) {
		status_t status = UnmapDcn401VbiosRom(fVbiosArea);
		if (status != B_OK)
			return status;
		fVbiosArea = -1;
		fVbiosBytes = nullptr;
		fVbiosSize = 0;
	}

	if (fMappedArea >= B_OK) {
		status_t status = UnmapDcn401RegisterBar(fMappedArea);
		if (status != B_OK)
			return status;
		fMappedArea = -1;
		fMmioBase = nullptr;
	}


	if (fCommandSaved) {
		if (fPci == nullptr || fPci->read_pci_config == nullptr
			|| fPci->write_pci_config == nullptr) {
			return B_ERROR;
		}
		if (fMemoryDecodeChanged) {
			const uint32 currentCommand = fPci->read_pci_config(fInfo.bus,
				fInfo.device, fInfo.function, PCI_command, 2);
			if (currentCommand == 0xffffffff)
				return B_ERROR;
			uint16 restoreCommand = RestorePciMemoryDecodeBit(
				(uint16)(currentCommand & 0xffff), fOriginalCommand);
			fPci->write_pci_config(fInfo.bus, fInfo.device, fInfo.function,
				PCI_command, 2, restoreCommand);
			const uint32 verifiedCommand = fPci->read_pci_config(fInfo.bus,
				fInfo.device, fInfo.function, PCI_command, 2);
			if (verifiedCommand == 0xffffffff
				|| (verifiedCommand & PCI_command_memory)
				!= (fOriginalCommand & PCI_command_memory)) {
				return B_ERROR;
			}
		}
		fCommandSaved = false;
		fMemoryDecodeChanged = false;
		fBusMasteringChanged = false;
		fOriginalCommand = 0;
	}

	if (fReserved) {
		if (fPci == nullptr || fPci->unreserve_device == nullptr)
			return B_ERROR;
		status_t status = fPci->unreserve_device(fInfo.bus, fInfo.device,
			fInfo.function, "amdgpu_rdna4", this);
		if (status != B_OK)
			return status;
		fReserved = false;
	}
	fPci = nullptr;
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fRegisterBar, 0, sizeof(fRegisterBar));
	return B_OK;
}


bool
HaikuDcn401DeviceLease::IsAcquired() const
{
	return fReserved;
}


bool
HaikuDcn401DeviceLease::IsMapped() const
{
	return fMappedArea >= B_OK && fMmioBase != nullptr;
}


bool
HaikuDcn401DeviceLease::HasPendingCleanup() const
{
	return fReserved || fMappedArea >= B_OK || fVbiosArea >= B_OK
		|| fCommandSaved;
}


volatile uint8_t*
HaikuDcn401DeviceLease::MmioBase() const
{
	return fMmioBase;
}


area_id
HaikuDcn401DeviceLease::MappedArea() const
{
	return fMappedArea;
}


status_t
HaikuDcn401DeviceLease::MapVbiosRom()
{
	if (!fReserved || fPci == nullptr || fPci->read_pci_config == nullptr)
		return B_NOT_ALLOWED;
	if ((fInfo.header_type & PCI_header_type_mask)
		!= PCI_header_type_generic) {
		return B_BAD_VALUE;
	}
	if (fVbiosArea >= B_OK)
		return fVbiosBytes != nullptr ? B_OK : B_ERROR;

	const uint32 romBar = fPci->read_pci_config(fInfo.bus, fInfo.device,
		fInfo.function, PCI_rom_base, 4);
	if (romBar == 0xffffffff)
		return B_ERROR;
	// Do not enable expansion-ROM decoding here. Mapping is permitted only
	// when firmware/boot policy already left the ROM BAR enabled.
	if ((romBar & PCI_rom_enable) == 0)
		return B_NOT_ALLOWED;

	const uint32 pciBase = romBar & PCI_rom_address_mask;
	const uint32 infoPciBase = fInfo.u.h0.rom_base_pci
		& PCI_rom_address_mask;
	const uint32 hostBase = fInfo.u.h0.rom_base;
	const uint32 romSize = fInfo.u.h0.rom_size;
	if (pciBase == 0 || pciBase != infoPciBase || hostBase == 0
		|| romSize < 0x200 || romSize > 2 * 1024 * 1024) {
		return B_BAD_VALUE;
	}

	area_id area = -1;
	const uint8_t* bytes = nullptr;
	status_t status = MapDcn401VbiosRom(hostBase, romSize, &area, &bytes);
	if (status != B_OK)
		return status;
	if (area < B_OK || bytes == nullptr) {
		if (area >= B_OK)
			(void)UnmapDcn401VbiosRom(area);
		return B_ERROR;
	}
	if (bytes[0] != 0x55 || bytes[1] != 0xaa) {
		status = UnmapDcn401VbiosRom(area);
		if (status != B_OK) {
			// Preserve a retryable mapping handle even though its contents
			// are not exposed to callers.
			fVbiosArea = area;
			return status;
		}
		return B_ERROR;
	}

	fVbiosArea = area;
	fVbiosBytes = bytes;
	fVbiosSize = romSize;
	return B_OK;
}


bool
HaikuDcn401DeviceLease::IsVbiosMapped() const
{
	return fVbiosArea >= B_OK && fVbiosBytes != nullptr && fVbiosSize != 0;
}


const uint8_t*
HaikuDcn401DeviceLease::VbiosBytes() const
{
	return IsVbiosMapped() ? fVbiosBytes : nullptr;
}


size_t
HaikuDcn401DeviceLease::VbiosSize() const
{
	return IsVbiosMapped() ? fVbiosSize : 0;
}

} // namespace amdgpu_rdna4
