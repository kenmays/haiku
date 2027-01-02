/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_GFX12_PTE_H
#define AMDGPU_RDNA4_GFX12_PTE_H

#include <cstdint>

#include "gtt_dma_mapping.h"

namespace amd::rdna4 {

// GFX12.0 memory-type encodings from AMD's soc_v1_0_enum.h.
enum class Gfx12MemoryType : uint8_t {
	NonCached = 0,
	Uncached = 3
};

// Linux GMC v12.0 defines this PTE/DMA format for GC IP 12.0.0 and 12.0.1.
bool IsGfx12_0PteFormatSupported(uint8_t major, uint8_t minor,
	uint8_t revision);

struct Gfx12PteAttributes {
	Gfx12MemoryType memoryType;
	bool valid;
	bool system;
	bool snooped;
	bool readable;
	bool writable;
	bool executable;
};

// Encodes a 4 KiB GFX12.0 PTE for Navi 48-class GC 12.0.x.
// The DMA address limit is deliberately 44 bits (GMC v12.0), even though
// the PTE address field itself is 48 bits wide.
bool EncodeGfx12Pte(uint64_t dmaAddress,
	const Gfx12PteAttributes& attributes, uint64_t* pte);

// Builds a flat, contiguous GART leaf-PTE array from an already validated
// scatter/gather DMA mapping. This does not allocate page tables, program a
// VM hub, or publish/invalidate entries. Output is unchanged on failure.
bool BuildGfx12GartPtes(const GttDmaSegment* segments,
	size_t segmentCount, uint64_t pageCount,
	const Gfx12PteAttributes& attributes, uint64_t* ptes,
	size_t pteCapacity);

} // namespace amd::rdna4

#endif
