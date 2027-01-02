#include "vram_allocator.h"

#include <string.h>

namespace amdgpu_rdna4 {

VramRangeAllocator::VramRangeAllocator()
	:
	fFreeCount(0),
	fUsedCount(0),
	fTotalSize(0),
	fInitialized(false)
{
	memset(fFreeRanges, 0, sizeof(fFreeRanges));
	memset(fUsedRanges, 0, sizeof(fUsedRanges));
}


VramRangeStatus
VramRangeAllocator::Initialize(uint64_t totalSize)
{
	if (fInitialized)
		return VramRangeStatus::AlreadyInitialized;
	if (totalSize == 0)
		return VramRangeStatus::InvalidArgument;

	memset(fFreeRanges, 0, sizeof(fFreeRanges));
	memset(fUsedRanges, 0, sizeof(fUsedRanges));
	fFreeRanges[0] = {0, totalSize};
	fFreeCount = 1;
	fUsedCount = 0;
	fTotalSize = totalSize;
	fInitialized = true;
	return VramRangeStatus::Ok;
}


bool
VramRangeAllocator::IsPowerOfTwo(uint64_t value)
{
	return value != 0 && (value & (value - 1)) == 0;
}


void
VramRangeAllocator::InsertUsedRange(uint64_t offset, uint64_t size,
	VramRangeKind kind)
{
	size_t index = 0;
	while (index < fUsedCount && fUsedRanges[index].offset < offset)
		++index;
	for (size_t i = fUsedCount; i > index; --i)
		fUsedRanges[i] = fUsedRanges[i - 1];
	fUsedRanges[index] = {offset, size, kind, 0};
	++fUsedCount;
}


void
VramRangeAllocator::RemoveUsedRange(size_t index)
{
	for (size_t i = index + 1; i < fUsedCount; ++i)
		fUsedRanges[i - 1] = fUsedRanges[i];
	--fUsedCount;
	fUsedRanges[fUsedCount] = {};
}


VramRangeStatus
VramRangeAllocator::ReserveRange(uint64_t offset, uint64_t size,
	VramRangeKind kind)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	if (size == 0)
		return VramRangeStatus::InvalidArgument;
	if (offset > fTotalSize || size > fTotalSize - offset)
		return VramRangeStatus::OutOfRange;
	if (fUsedCount == kMaxRanges)
		return VramRangeStatus::TooManyRanges;

	const uint64_t end = offset + size;
	for (size_t i = 0; i < fFreeCount; ++i) {
		const uint64_t freeEnd = fFreeRanges[i].offset
			+ fFreeRanges[i].size;
		if (offset < fFreeRanges[i].offset || end > freeEnd)
			continue;

		const uint64_t leftSize = offset - fFreeRanges[i].offset;
		const uint64_t rightSize = freeEnd - end;
		if (leftSize != 0 && rightSize != 0 && fFreeCount == kMaxRanges)
			return VramRangeStatus::TooManyRanges;

		if (leftSize != 0 && rightSize != 0) {
			fFreeRanges[i].size = leftSize;
			for (size_t j = fFreeCount; j > i + 1; --j)
				fFreeRanges[j] = fFreeRanges[j - 1];
			fFreeRanges[i + 1] = {end, rightSize};
			++fFreeCount;
		} else if (leftSize != 0) {
			fFreeRanges[i].size = leftSize;
		} else if (rightSize != 0) {
			fFreeRanges[i] = {end, rightSize};
		} else {
			for (size_t j = i + 1; j < fFreeCount; ++j)
				fFreeRanges[j - 1] = fFreeRanges[j];
			--fFreeCount;
			fFreeRanges[fFreeCount] = {};
		}
		InsertUsedRange(offset, size, kind);
		return VramRangeStatus::Ok;
	}
	return VramRangeStatus::Overlap;
}


VramRangeStatus
VramRangeAllocator::InsertFreeRange(uint64_t offset, uint64_t size)
{
	const uint64_t end = offset + size;
	size_t index = 0;
	while (index < fFreeCount && fFreeRanges[index].offset < offset)
		++index;

	const bool hasPrevious = index > 0;
	const bool hasNext = index < fFreeCount;
	const uint64_t previousEnd = hasPrevious
		? fFreeRanges[index - 1].offset + fFreeRanges[index - 1].size : 0;
	if (hasPrevious && previousEnd > offset)
		return VramRangeStatus::Overlap;
	if (hasNext && fFreeRanges[index].offset < end)
		return VramRangeStatus::Overlap;

	const bool joinsPrevious = hasPrevious && previousEnd == offset;
	const bool joinsNext = hasNext && fFreeRanges[index].offset == end;
	if (joinsPrevious && joinsNext) {
		fFreeRanges[index - 1].size += size + fFreeRanges[index].size;
		for (size_t i = index + 1; i < fFreeCount; ++i)
			fFreeRanges[i - 1] = fFreeRanges[i];
		--fFreeCount;
		fFreeRanges[fFreeCount] = {};
	} else if (joinsPrevious) {
		fFreeRanges[index - 1].size += size;
	} else if (joinsNext) {
		fFreeRanges[index].offset = offset;
		fFreeRanges[index].size += size;
	} else {
		if (fFreeCount == kMaxRanges)
			return VramRangeStatus::TooManyRanges;
		for (size_t i = fFreeCount; i > index; --i)
			fFreeRanges[i] = fFreeRanges[i - 1];
		fFreeRanges[index] = {offset, size};
		++fFreeCount;
	}
	return VramRangeStatus::Ok;
}


VramRangeStatus
VramRangeAllocator::Allocate(uint64_t size, uint64_t alignment,
	uint64_t* offset)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	if (offset == nullptr || size == 0 || !IsPowerOfTwo(alignment))
		return VramRangeStatus::InvalidArgument;

	for (size_t i = 0; i < fFreeCount; ++i) {
		const uint64_t freeStart = fFreeRanges[i].offset;
		const uint64_t freeEnd = freeStart + fFreeRanges[i].size;
		if (freeStart > UINT64_MAX - (alignment - 1))
			continue;
		const uint64_t aligned = (freeStart + alignment - 1)
			& ~(alignment - 1);
		if (aligned > freeEnd || size > freeEnd - aligned)
			continue;
		VramRangeStatus status = ReserveRange(aligned, size,
			VramRangeKind::Allocation);
		if (status != VramRangeStatus::Ok)
			return status;
		*offset = aligned;
		return VramRangeStatus::Ok;
	}
	return VramRangeStatus::OutOfMemory;
}


VramRangeStatus
VramRangeAllocator::Free(uint64_t offset, uint64_t size)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	if (size == 0)
		return VramRangeStatus::InvalidArgument;

	for (size_t i = 0; i < fUsedCount; ++i) {
		if (fUsedRanges[i].offset == offset && fUsedRanges[i].size == size
			&& fUsedRanges[i].kind == VramRangeKind::Allocation) {
			if (fUsedRanges[i].pinCount != 0)
				return VramRangeStatus::Pinned;
			VramRangeStatus status = InsertFreeRange(offset, size);
			if (status != VramRangeStatus::Ok)
				return status;
			RemoveUsedRange(i);
			return VramRangeStatus::Ok;
		}
	}
	return VramRangeStatus::NotAllocated;
}



VramRangeStatus
VramRangeAllocator::PinAllocatedRange(uint64_t offset, uint64_t size)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	if (size == 0 || offset > fTotalSize || size > fTotalSize - offset)
		return VramRangeStatus::OutOfRange;
	const uint64_t end = offset + size;
	for (size_t i = 0; i < fUsedCount; ++i) {
		const uint64_t usedEnd = fUsedRanges[i].offset + fUsedRanges[i].size;
		if (fUsedRanges[i].kind != VramRangeKind::Allocation
			|| offset < fUsedRanges[i].offset || end > usedEnd) {
			continue;
		}
		if (fUsedRanges[i].pinCount == UINT32_MAX)
			return VramRangeStatus::Pinned;
		++fUsedRanges[i].pinCount;
		return VramRangeStatus::Ok;
	}
	return VramRangeStatus::NotAllocated;
}


VramRangeStatus
VramRangeAllocator::UnpinAllocatedRange(uint64_t offset, uint64_t size)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	if (size == 0 || offset > fTotalSize || size > fTotalSize - offset)
		return VramRangeStatus::OutOfRange;
	const uint64_t end = offset + size;
	for (size_t i = 0; i < fUsedCount; ++i) {
		const uint64_t usedEnd = fUsedRanges[i].offset + fUsedRanges[i].size;
		if (fUsedRanges[i].kind != VramRangeKind::Allocation
			|| offset < fUsedRanges[i].offset || end > usedEnd) {
			continue;
		}
		if (fUsedRanges[i].pinCount == 0)
			return VramRangeStatus::NotAllocated;
		--fUsedRanges[i].pinCount;
		return VramRangeStatus::Ok;
	}
	return VramRangeStatus::NotAllocated;
}


VramRangeStatus
VramRangeAllocator::ReserveTmr(uint64_t offset, uint64_t size)
{
	return ReserveRange(offset, size, VramRangeKind::Tmr);
}


VramRangeStatus
VramRangeAllocator::ReleaseTmr(uint64_t offset, uint64_t size)
{
	if (!fInitialized)
		return VramRangeStatus::NotInitialized;
	for (size_t i = 0; i < fUsedCount; ++i) {
		if (fUsedRanges[i].offset == offset && fUsedRanges[i].size == size
			&& fUsedRanges[i].kind == VramRangeKind::Tmr) {
			VramRangeStatus status = InsertFreeRange(offset, size);
			if (status != VramRangeStatus::Ok)
				return status;
			RemoveUsedRange(i);
			return VramRangeStatus::Ok;
		}
	}
	return VramRangeStatus::NotAllocated;
}


bool
VramRangeAllocator::IsRangeReserved(uint64_t offset, uint64_t size) const
{
	if (!fInitialized || size == 0 || offset > fTotalSize
		|| size > fTotalSize - offset) {
		return false;
	}
	const uint64_t end = offset + size;
	for (size_t i = 0; i < fUsedCount; ++i) {
		const uint64_t usedEnd = fUsedRanges[i].offset + fUsedRanges[i].size;
		if (offset < usedEnd && fUsedRanges[i].offset < end)
			return true;
	}
	return false;
}


bool
VramRangeAllocator::IsAllocatedRange(uint64_t offset, uint64_t size) const
{
	if (!fInitialized || size == 0 || offset > fTotalSize
		|| size > fTotalSize - offset) {
		return false;
	}
	const uint64_t end = offset + size;
	for (size_t i = 0; i < fUsedCount; ++i) {
		const uint64_t usedEnd = fUsedRanges[i].offset
			+ fUsedRanges[i].size;
		if (fUsedRanges[i].kind == VramRangeKind::Allocation
			&& offset >= fUsedRanges[i].offset && end <= usedEnd) {
			return true;
		}
	}
	return false;
}


uint64_t
VramRangeAllocator::TotalSize() const
{
	return fTotalSize;
}


uint64_t
VramRangeAllocator::FreeSize() const
{
	uint64_t total = 0;
	for (size_t i = 0; i < fFreeCount; ++i)
		total += fFreeRanges[i].size;
	return total;
}


bool
VramRangeAllocator::IsInitialized() const
{
	return fInitialized;
}

} // namespace amdgpu_rdna4
