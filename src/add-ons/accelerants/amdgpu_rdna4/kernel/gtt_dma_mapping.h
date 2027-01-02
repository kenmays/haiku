/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_GTT_DMA_MAPPING_H
#define AMDGPU_RDNA4_GTT_DMA_MAPPING_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

// One already-established device-visible DMA segment. dmaAddress is a PCI
// bus/DMA address returned by the platform mapping layer, never a CPU
// virtual/physical address or a GPU virtual address.
struct GttDmaSegment {
	uint64_t dmaAddress;
	uint64_t size;
};

// Validate a complete page-granular DMA mapping before GPU PTE construction.
// Segments may be scatter/gather unless requireContiguous is true.
bool ValidateGttDmaSegments(const GttDmaSegment* segments,
	size_t segmentCount, uint64_t mappingSize, uint64_t pageSize,
	uint8_t dmaAddressBits, bool requireContiguous);

} // namespace amd::rdna4

#endif
