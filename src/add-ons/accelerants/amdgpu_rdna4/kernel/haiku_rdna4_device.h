/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Top-level PCI lease and DCN401 AUX stack composition.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_RDNA4_DEVICE_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_RDNA4_DEVICE_H

#include "haiku_pci_device.h"
#include "haiku_aux_device.h"
#include "discovery_bootstrap.h"

namespace amdgpu_rdna4 {

class HaikuRdna4Device {
public:
	HaikuRdna4Device();
	~HaikuRdna4Device();

	status_t AcquirePci(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar);
	status_t ReadDiscoveryBootstrap(
		DiscoveryBootstrapRegisters* registers) const;
	status_t InitializeAux(uint8_t auxInstance,
		const uint32_t* dcnRegOffsets, size_t offsetCount);
	status_t Initialize(pci_module_info* pci, const pci_info& info,
		const Dcn401RegisterBar& registerBar, uint8_t auxInstance,
		const uint32_t* dcnRegOffsets, size_t offsetCount);
	status_t Shutdown();

	bool IsPciAcquired() const;
	volatile uint8_t* MmioBase() const;
	size_t MmioSize() const;
	bool IsAuxInitialized() const;
	bool IsInitialized() const;
	DpAuxChannel* AuxChannel() const;

private:
	HaikuRdna4Device(const HaikuRdna4Device&);
	HaikuRdna4Device& operator=(const HaikuRdna4Device&);

	HaikuDcn401DeviceLease fLease;
	HaikuDcn401AuxDevice fAux;
	Dcn401RegisterBar fRegisterBar;
};

} // namespace amdgpu_rdna4

#endif
