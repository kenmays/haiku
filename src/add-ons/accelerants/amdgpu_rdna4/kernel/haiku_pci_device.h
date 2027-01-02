/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * PCI reservation and BAR5 mapping lifetime for the RDNA4 kernel driver.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_PCI_DEVICE_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_PCI_DEVICE_H

#include <PCI.h>
#include <SupportDefs.h>

#include "haiku_mmio_platform.h"

namespace amdgpu_rdna4 {

class HaikuDcn401DeviceLease {
public:
	HaikuDcn401DeviceLease();
	~HaikuDcn401DeviceLease();

	status_t Acquire(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar);

	// Call Release() explicitly before destroying the lease. If Release()
	// fails, keep this object alive and retry; its reservation cookie and
	// remaining ownership state are required for a safe retry.
	status_t Release();

	// Map only an already-enabled PCI option ROM. This method never enables
	// ROM decode or modifies the ROM BAR.
	status_t MapVbiosRom();

	// Explicit DMA gate. Call only after device-visible DMA buffers have
	// been allocated and validated; Release() restores the original bit.
	status_t EnableBusMastering();
	status_t DisableBusMastering();

	bool IsAcquired() const;
	bool IsMapped() const;
	// True while any PCI reservation, mapping, or saved config state remains.
	bool HasPendingCleanup() const;
	volatile uint8_t* MmioBase() const;
	area_id MappedArea() const;
	bool IsVbiosMapped() const;
	const uint8_t* VbiosBytes() const;
	size_t VbiosSize() const;

private:
	HaikuDcn401DeviceLease(const HaikuDcn401DeviceLease&);
	HaikuDcn401DeviceLease& operator=(const HaikuDcn401DeviceLease&);
	status_t SetBusMastering(bool enabled);

	pci_module_info* fPci;
	pci_info fInfo;
	Dcn401RegisterBar fRegisterBar;
	area_id fMappedArea;
	volatile uint8_t* fMmioBase;
	area_id fVbiosArea;
	const uint8_t* fVbiosBytes;
	size_t fVbiosSize;
	bool fReserved;
	bool fCommandSaved;
	bool fMemoryDecodeChanged;
	bool fBusMasteringChanged;
	uint16 fOriginalCommand;
};

} // namespace amdgpu_rdna4

#endif
