/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_GPU_VA_ALLOCATOR_H
#define AMDGPU_RDNA4_GPU_VA_ALLOCATOR_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

struct GpuVaRange {
	uint64_t base;
	uint64_t size;
};

// Fixed-storage first-fit allocator for a GPU virtual-address aperture.
// Caller supplies both arrays, avoiding heap allocation in kernel paths.
// A successful allocation must be returned with the exact base and size.
class GpuVaAllocator {
public:
	GpuVaAllocator();

	bool Init(uint64_t apertureBase, uint64_t apertureSize,
		GpuVaRange* freeRanges, size_t freeCapacity,
		GpuVaRange* allocations, size_t allocationCapacity);

	bool Allocate(uint64_t size, uint64_t alignment, uint64_t* gpuVa);
	bool Free(uint64_t gpuVa, uint64_t size);
	bool IsInitialized() const;

private:
	GpuVaRange* fFreeRanges;
	GpuVaRange* fAllocations;
	size_t fFreeCount;
	size_t fFreeCapacity;
	size_t fAllocationCount;
	size_t fAllocationCapacity;
	uint64_t fApertureBase;
	uint64_t fApertureSize;
	bool fInitialized;
};

} // namespace amd::rdna4

#endif
