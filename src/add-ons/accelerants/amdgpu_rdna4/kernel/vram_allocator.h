/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Fixed-capacity, portable VRAM range allocator with reserved-range support.
 */
#ifndef HAIKU_AMDGPU_RDNA4_VRAM_ALLOCATOR_H
#define HAIKU_AMDGPU_RDNA4_VRAM_ALLOCATOR_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

enum class VramRangeStatus : uint8_t {
	Ok,
	InvalidArgument,
	NotInitialized,
	AlreadyInitialized,
	OutOfRange,
	Overlap,
	OutOfMemory,
	TooManyRanges,
	NotAllocated,
	Pinned
};

enum class VramRangeKind : uint8_t {
	Allocation,
	Tmr
};

class VramRangeAllocator {
public:
	VramRangeAllocator();

	VramRangeStatus Initialize(uint64_t totalSize);
	VramRangeStatus Allocate(uint64_t size, uint64_t alignment,
		uint64_t* offset);
	VramRangeStatus Free(uint64_t offset, uint64_t size);
	VramRangeStatus PinAllocatedRange(uint64_t offset, uint64_t size);
	VramRangeStatus UnpinAllocatedRange(uint64_t offset, uint64_t size);
	VramRangeStatus ReserveTmr(uint64_t offset, uint64_t size);
	VramRangeStatus ReleaseTmr(uint64_t offset, uint64_t size);

	bool IsRangeReserved(uint64_t offset, uint64_t size) const;
	bool IsAllocatedRange(uint64_t offset, uint64_t size) const;
	uint64_t TotalSize() const;
	uint64_t FreeSize() const;
	bool IsInitialized() const;

private:
	static const size_t kMaxRanges = 128;

	struct Range {
		uint64_t offset;
		uint64_t size;
	};

	struct UsedRange {
		uint64_t offset;
		uint64_t size;
		VramRangeKind kind;
		uint32_t pinCount;
	};

	VramRangeStatus ReserveRange(uint64_t offset, uint64_t size,
		VramRangeKind kind);
	VramRangeStatus InsertFreeRange(uint64_t offset, uint64_t size);
	void InsertUsedRange(uint64_t offset, uint64_t size,
		VramRangeKind kind);
	void RemoveUsedRange(size_t index);
	static bool IsPowerOfTwo(uint64_t value);

	Range fFreeRanges[kMaxRanges];
	UsedRange fUsedRanges[kMaxRanges];
	size_t fFreeCount;
	size_t fUsedCount;
	uint64_t fTotalSize;
	bool fInitialized;
};

} // namespace amdgpu_rdna4

#endif
