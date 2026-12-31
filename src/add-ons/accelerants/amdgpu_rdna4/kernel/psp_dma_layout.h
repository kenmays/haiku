/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_DMA_LAYOUT_H
#define AMDGPU_RDNA4_PSP_DMA_LAYOUT_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

struct PspDmaLayout {
	uint64_t alignedBusAddress;
	size_t offset;
	uint32_t addressInMiB;
};

// Pure range/alignment validation shared by the kernel allocator and tests.
// The PSP v14 C2PMSG36 address is expressed in MiB units.
bool CalculatePspDmaLayout(uint64_t busBase, size_t allocationSize,
	size_t stagingSize, PspDmaLayout* layout);

} // namespace amd::rdna4

#endif
