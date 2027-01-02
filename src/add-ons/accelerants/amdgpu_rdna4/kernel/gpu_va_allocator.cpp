/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "gpu_va_allocator.h"

#include <limits>

namespace amd::rdna4 {

GpuVaAllocator::GpuVaAllocator()
	:
	fFreeRanges(nullptr),
	fAllocations(nullptr),
	fFreeCount(0),
	fFreeCapacity(0),
	fAllocationCount(0),
	fAllocationCapacity(0),
	fApertureBase(0),
	fApertureSize(0),
	fInitialized(false)
{
}


bool
GpuVaAllocator::Init(uint64_t apertureBase, uint64_t apertureSize,
	GpuVaRange* freeRanges, size_t freeCapacity,
	GpuVaRange* allocations, size_t allocationCapacity)
{
	if (fInitialized || apertureSize == 0 || freeRanges == nullptr
		|| allocations == nullptr || freeCapacity == 0
		|| allocationCapacity == 0
		|| apertureSize - 1 > std::numeric_limits<uint64_t>::max()
			- apertureBase) {
		return false;
	}

	fFreeRanges = freeRanges;
	fAllocations = allocations;
	fFreeCapacity = freeCapacity;
	fAllocationCapacity = allocationCapacity;
	fFreeCount = 1;
	fAllocationCount = 0;
	fApertureBase = apertureBase;
	fApertureSize = apertureSize;
	fFreeRanges[0] = {apertureBase, apertureSize};
	fInitialized = true;
	return true;
}


bool
GpuVaAllocator::Allocate(uint64_t size, uint64_t alignment, uint64_t* gpuVa)
{
	if (!fInitialized || gpuVa == nullptr || size == 0 || alignment == 0
		|| (alignment & (alignment - 1)) != 0
		|| fAllocationCount == fAllocationCapacity) {
		return false;
	}

	for (size_t i = 0; i < fFreeCount; ++i) {
		const GpuVaRange range = fFreeRanges[i];
		const uint64_t mask = alignment - 1;
		if (range.base > std::numeric_limits<uint64_t>::max() - mask)
			continue;
		const uint64_t alignedBase = (range.base + mask) & ~mask;
		const uint64_t prefix = alignedBase - range.base;
		if (prefix > range.size || size > range.size - prefix)
			continue;

		const uint64_t suffixBase = alignedBase + size;
		const uint64_t suffix = range.size - prefix - size;
		const size_t newFreeCount = fFreeCount
			- 1 + (prefix != 0 ? 1 : 0) + (suffix != 0 ? 1 : 0);
		if (newFreeCount > fFreeCapacity)
			return false;

		if (prefix != 0 && suffix != 0) {
			fFreeRanges[i] = {range.base, prefix};
			fFreeRanges[i + 1] = {suffixBase, suffix};
			for (size_t j = fFreeCount; j > i + 1; --j)
				fFreeRanges[j] = fFreeRanges[j - 1];
			++fFreeCount;
		} else if (prefix != 0) {
			fFreeRanges[i] = {range.base, prefix};
		} else if (suffix != 0) {
			fFreeRanges[i] = {suffixBase, suffix};
		} else {
			for (size_t j = i; j + 1 < fFreeCount; ++j)
				fFreeRanges[j] = fFreeRanges[j + 1];
			--fFreeCount;
		}

		fAllocations[fAllocationCount++] = {alignedBase, size};
		*gpuVa = alignedBase;
		return true;
	}
	return false;
}


bool
GpuVaAllocator::Free(uint64_t gpuVa, uint64_t size)
{
	if (!fInitialized || size == 0)
		return false;

	size_t allocationIndex = fAllocationCount;
	for (size_t i = 0; i < fAllocationCount; ++i) {
		if (fAllocations[i].base == gpuVa && fAllocations[i].size == size) {
			allocationIndex = i;
			break;
		}
	}
	if (allocationIndex == fAllocationCount)
		return false;

	if (gpuVa < fApertureBase || size > fApertureSize
		|| gpuVa - fApertureBase > fApertureSize - size) {
		return false;
	}

	size_t insertAt = 0;
	while (insertAt < fFreeCount && fFreeRanges[insertAt].base < gpuVa)
		++insertAt;

	const uint64_t end = gpuVa + size;
	if (insertAt > 0) {
		const GpuVaRange& previous = fFreeRanges[insertAt - 1];
		if (previous.size > std::numeric_limits<uint64_t>::max()
			- previous.base || previous.base + previous.size > gpuVa) {
			return false;
		}
	}
	if (insertAt < fFreeCount && end > fFreeRanges[insertAt].base)
		return false;

	const bool joinsPrevious = insertAt > 0
		&& fFreeRanges[insertAt - 1].base
			+ fFreeRanges[insertAt - 1].size == gpuVa;
	const bool joinsNext = insertAt < fFreeCount
		&& end == fFreeRanges[insertAt].base;
	if (!joinsPrevious && !joinsNext && fFreeCount == fFreeCapacity)
		return false;

	if (joinsPrevious && joinsNext) {
		fFreeRanges[insertAt - 1].size += size
			+ fFreeRanges[insertAt].size;
		for (size_t i = insertAt; i + 1 < fFreeCount; ++i)
			fFreeRanges[i] = fFreeRanges[i + 1];
		--fFreeCount;
	} else if (joinsPrevious) {
		fFreeRanges[insertAt - 1].size += size;
	} else if (joinsNext) {
		fFreeRanges[insertAt].base = gpuVa;
		fFreeRanges[insertAt].size += size;
	} else {
		for (size_t i = fFreeCount; i > insertAt; --i)
			fFreeRanges[i] = fFreeRanges[i - 1];
		fFreeRanges[insertAt] = {gpuVa, size};
		++fFreeCount;
	}

	for (size_t i = allocationIndex; i + 1 < fAllocationCount; ++i)
		fAllocations[i] = fAllocations[i + 1];
	--fAllocationCount;
	return true;
}


bool
GpuVaAllocator::IsInitialized() const
{
	return fInitialized;
}

} // namespace amd::rdna4
