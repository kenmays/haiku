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


bool
BuildGttDmaSegments(const GttPhysicalSegment* physicalSegments,
	size_t physicalSegmentCount, uint64_t pageSize, uint8_t dmaAddressBits,
	PhysicalToDmaAddress translate, void* context,
	GttDmaSegment* dmaSegments, size_t dmaSegmentCapacity,
	size_t* dmaSegmentCount)
{
	if (dmaSegmentCount == nullptr)
		return false;
	*dmaSegmentCount = 0;
	if (physicalSegments == nullptr || physicalSegmentCount == 0
		|| pageSize == 0 || (pageSize & (pageSize - 1)) != 0
		|| dmaAddressBits == 0 || dmaAddressBits > 64 || translate == nullptr
		|| dmaSegments == nullptr || dmaSegmentCapacity == 0) {
		return false;
	}

	for (size_t i = 0; i < physicalSegmentCount; ++i) {
		const GttPhysicalSegment& physical = physicalSegments[i];
		if (physical.size == 0
			|| (physical.physicalAddress & (pageSize - 1)) != 0
			|| (physical.size & (pageSize - 1)) != 0
			|| physical.size - 1
				> std::numeric_limits<uint64_t>::max()
					- physical.physicalAddress) {
			*dmaSegmentCount = 0;
			return false;
		}

		for (uint64_t offset = 0; offset < physical.size;
			offset += pageSize) {
			if (offset > std::numeric_limits<uint64_t>::max()
				- physical.physicalAddress) {
				*dmaSegmentCount = 0;
				return false;
			}
			const uint64_t physicalPage = physical.physicalAddress + offset;
			const uint64_t dmaAddress = translate(physicalPage, context);
			if (dmaAddress == 0 || (dmaAddress & (pageSize - 1)) != 0
				|| pageSize - 1 > std::numeric_limits<uint64_t>::max()
					- dmaAddress
				|| translate(physicalPage + pageSize - 1, context)
					!= dmaAddress + pageSize - 1) {
				*dmaSegmentCount = 0;
				return false;
			}

			if (*dmaSegmentCount != 0) {
				GttDmaSegment& previous =
					dmaSegments[*dmaSegmentCount - 1];
				if (previous.size <= std::numeric_limits<uint64_t>::max()
					- previous.dmaAddress
					&& previous.dmaAddress + previous.size == dmaAddress) {
					if (pageSize > std::numeric_limits<uint64_t>::max()
						- previous.size) {
						*dmaSegmentCount = 0;
						return false;
					}
					previous.size += pageSize;
					continue;
				}
			}

			if (*dmaSegmentCount == dmaSegmentCapacity) {
				*dmaSegmentCount = 0;
				return false;
			}
			dmaSegments[*dmaSegmentCount] = { dmaAddress, pageSize };
			++*dmaSegmentCount;
		}
	}

	uint64_t totalSize = 0;
	for (size_t i = 0; i < *dmaSegmentCount; ++i) {
		if (dmaSegments[i].size > std::numeric_limits<uint64_t>::max()
			- totalSize) {
			*dmaSegmentCount = 0;
			return false;
		}
		totalSize += dmaSegments[i].size;
	}
	if (!ValidateGttDmaSegments(dmaSegments, *dmaSegmentCount, totalSize,
		pageSize, dmaAddressBits, false)) {
		*dmaSegmentCount = 0;
		return false;
	}
	return true;
}

} // namespace amd::rdna4
