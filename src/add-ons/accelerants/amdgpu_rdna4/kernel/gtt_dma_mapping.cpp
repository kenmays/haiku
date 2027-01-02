/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "gtt_dma_mapping.h"

#include <limits>

namespace amd::rdna4 {

bool
ValidateGttDmaSegments(const GttDmaSegment* segments, size_t segmentCount,
	uint64_t mappingSize, uint64_t pageSize, uint8_t dmaAddressBits,
	bool requireContiguous)
{
	if (segments == nullptr || segmentCount == 0 || mappingSize == 0
		|| pageSize == 0 || (pageSize & (pageSize - 1)) != 0
		|| dmaAddressBits == 0 || dmaAddressBits > 64
		|| (mappingSize & (pageSize - 1)) != 0) {
		return false;
	}

	const uint64_t maximumAddress = dmaAddressBits == 64
		? std::numeric_limits<uint64_t>::max()
		: (uint64_t(1) << dmaAddressBits) - 1;
	uint64_t totalSize = 0;
	uint64_t previousEnd = 0;

	for (size_t i = 0; i < segmentCount; ++i) {
		const GttDmaSegment& segment = segments[i];
		if (segment.size == 0 || (segment.dmaAddress & (pageSize - 1)) != 0
			|| (segment.size & (pageSize - 1)) != 0
			|| segment.dmaAddress > maximumAddress
			|| segment.size - 1 > maximumAddress - segment.dmaAddress
			|| segment.size > std::numeric_limits<uint64_t>::max() - totalSize) {
			return false;
		}

		if (i != 0 && requireContiguous
			&& (previousEnd == std::numeric_limits<uint64_t>::max()
				|| segment.dmaAddress != previousEnd + 1)) {
			return false;
		}

		totalSize += segment.size;
		previousEnd = segment.dmaAddress + segment.size - 1;
		if (totalSize > mappingSize)
			return false;
	}

	return totalSize == mappingSize;
}

} // namespace amd::rdna4
