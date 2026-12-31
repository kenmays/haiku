/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Temporary BAR5 mapping used to read Navi48 global discovery registers
 * before IP Discovery provides the DCN segment offsets.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_REGISTERS_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_REGISTERS_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "discovery_registers.h"
#include "haiku_mmio_platform.h"
#include "pci_resources.h"

namespace amdgpu_rdna4 {

class HaikuDcn401DiscoveryRegisters {
public:
	HaikuDcn401DiscoveryRegisters();
	~HaikuDcn401DiscoveryRegisters();

	status_t Initialize(const Dcn401RegisterBar& registerBar);
	void Shutdown();

	Dcn401DiscoveryRegisterStatus ReadTmrSnapshot(bool isVirtualFunction,
		Dcn401DiscoveryTmrSnapshot* snapshot);

	Dcn401DiscoveryRegisterStatus ApplyTmrSnapshot(
		const Dcn401DiscoveryTmrSnapshot& snapshot,
		DiscoveryTmrInputs* inputs) const;

private:
	area_id fMappedArea;
	void* fMmioBase;
	uint32_t fGlobalOffsets[1];
	HaikuDcn401AuxPlatformOps fPlatformOps;
	Dcn401AuxMmioWindow* fWindow;
	Dcn401DiscoveryRegisterReader* fReader;
};

} // namespace amdgpu_rdna4

#endif
