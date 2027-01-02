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
	status_t InitializeMapped(volatile uint8_t* mmioBase, size_t mmioSize);
	void Shutdown();
	bool IsInitialized() const;

	Dcn401DiscoveryRegisterStatus ReadMmhubVramBase(
		const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mmhubInstance,
		uint64_t* vramMcBase);
	Dcn401DiscoveryRegisterStatus ReadTmrSnapshot(bool isVirtualFunction,
		Dcn401DiscoveryTmrSnapshot* snapshot);


	Dcn401DiscoveryRegisterStatus ApplyTmrSnapshot(
		const Dcn401DiscoveryTmrSnapshot& snapshot,
		DiscoveryTmrInputs* inputs);

private:
	area_id fMappedArea;
	volatile uint8_t* fMmioBase;
	uint32_t fGlobalOffsets[1];
	HaikuDcn401AuxMmioPlatformOps fPlatformOps;
	Dcn401AuxMmioWindow* fWindow;
	Dcn401DiscoveryRegisterReader* fReader;
	bool fOwnsMapping;
};

} // namespace amdgpu_rdna4

#endif
