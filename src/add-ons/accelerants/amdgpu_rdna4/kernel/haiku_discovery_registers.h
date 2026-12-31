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
#include "vram_mm_index.h"

namespace amdgpu_rdna4 {

class HaikuDcn401DiscoveryRegisters : public VramIndexRegisterIo {
public:
	HaikuDcn401DiscoveryRegisters();
	~HaikuDcn401DiscoveryRegisters();

	status_t Initialize(const Dcn401RegisterBar& registerBar);
	status_t InitializeMapped(volatile uint8_t* mmioBase, size_t mmioSize);
	void Shutdown();
	bool IsInitialized() const;

	Dcn401DiscoveryRegisterStatus ReadTmrSnapshot(bool isVirtualFunction,
		Dcn401DiscoveryTmrSnapshot* snapshot);

	bool Lock();
	void Unlock();
	bool ReadRegister(uint32_t index, uint32_t* value);
	bool WriteRegister(uint32_t index, uint32_t value);
	VramReadStatus ReadVram(uint64_t offset, void* destination, size_t size);

	Dcn401DiscoveryRegisterStatus ApplyTmrSnapshot(
		const Dcn401DiscoveryTmrSnapshot& snapshot,
		DiscoveryTmrInputs* inputs) const;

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
