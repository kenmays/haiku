#include "haiku_pci_device.h"

#include <string.h>

namespace amdgpu_rdna4 {

HaikuDcn401DeviceLease::HaikuDcn401DeviceLease()
	:
	fPci(nullptr),
	fMappedArea(-1),
	fMmioBase(nullptr),
	fReserved(false),
	fCommandSaved(false),
	fMemoryDecodeChanged(false),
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
	if ((fOriginalCommand & PCI_command_memory) == 0) {
		fMemoryDecodeChanged = true;
		pci->write_pci_config(info.bus, info.device, info.function,
			PCI_command, 2, fOriginalCommand | PCI_command_memory);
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
HaikuDcn401DeviceLease::Release()
{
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
	return fReserved || fMappedArea >= B_OK || fCommandSaved;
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

} // namespace amdgpu_rdna4
