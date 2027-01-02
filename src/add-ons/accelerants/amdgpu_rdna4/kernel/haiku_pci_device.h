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

	bool IsAcquired() const;
	bool IsMapped() const;
	// True while any PCI reservation, mapping, or saved config state remains.
	bool HasPendingCleanup() const;
	volatile uint8_t* MmioBase() const;
	area_id MappedArea() const;

private:
	HaikuDcn401DeviceLease(const HaikuDcn401DeviceLease&);
	HaikuDcn401DeviceLease& operator=(const HaikuDcn401DeviceLease&);

	pci_module_info* fPci;
	pci_info fInfo;
	Dcn401RegisterBar fRegisterBar;
	area_id fMappedArea;
	volatile uint8_t* fMmioBase;
	bool fReserved;
	bool fCommandSaved;
	bool fMemoryDecodeChanged;
	uint16 fOriginalCommand;
};

} // namespace amdgpu_rdna4

#endif
