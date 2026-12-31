#include "../kernel/vram_allocator.h"

#include <assert.h>

using namespace amdgpu_rdna4;

int
main()
{
	VramRangeAllocator allocator;
	uint64_t offset = 0;
	assert(allocator.Allocate(4096, 4096, &offset)
		== VramRangeStatus::NotInitialized);
	assert(allocator.Initialize(64ULL * 1024 * 1024)
		== VramRangeStatus::Ok);
	assert(allocator.Initialize(32ULL * 1024 * 1024)
		== VramRangeStatus::AlreadyInitialized);
	assert(allocator.FreeSize() == 64ULL * 1024 * 1024);

	assert(allocator.Allocate(1024 * 1024, 64 * 1024, &offset)
		== VramRangeStatus::Ok);
	assert(offset == 0);
	assert(allocator.IsRangeReserved(offset, 1024 * 1024));
	assert(allocator.IsAllocatedRange(offset, 4096));
	assert(allocator.PinAllocatedRange(offset + 16, 64) == VramRangeStatus::Ok);
	assert(allocator.PinAllocatedRange(offset + 32, 32) == VramRangeStatus::Ok);
	assert(allocator.Free(offset, 1024 * 1024) == VramRangeStatus::Pinned);
	assert(allocator.UnpinAllocatedRange(offset + 16, 64) == VramRangeStatus::Ok);
	assert(allocator.Free(offset, 1024 * 1024) == VramRangeStatus::Pinned);
	assert(allocator.UnpinAllocatedRange(offset + 32, 32) == VramRangeStatus::Ok);
	assert(!allocator.IsAllocatedRange(offset + 1024 * 1024 - 4, 8));

	const uint64_t tmrOffset = 64ULL * 1024 * 1024 - 64 * 1024;
	assert(allocator.ReserveTmr(tmrOffset, 10 * 1024)
		== VramRangeStatus::Ok);
	assert(allocator.IsRangeReserved(tmrOffset, 10 * 1024));
	assert(!allocator.IsAllocatedRange(tmrOffset, 4096));
	assert(allocator.ReserveTmr(tmrOffset, 10 * 1024)
		== VramRangeStatus::Overlap);

	assert(allocator.Allocate(2 * 1024 * 1024, 64 * 1024, &offset)
		== VramRangeStatus::Ok);
	assert(offset == 1024 * 1024);
	assert(allocator.IsRangeReserved(offset, 2 * 1024 * 1024));
	assert(allocator.Free(0, 1024 * 1024) == VramRangeStatus::Ok);
	assert(allocator.Free(0, 1024 * 1024) == VramRangeStatus::NotAllocated);
	assert(allocator.Free(offset, 2 * 1024 * 1024) == VramRangeStatus::Ok);
	assert(allocator.ReleaseTmr(tmrOffset, 10 * 1024)
		== VramRangeStatus::Ok);
	assert(!allocator.IsRangeReserved(tmrOffset, 10 * 1024));
	assert(allocator.FreeSize() == allocator.TotalSize());

	assert(allocator.ReserveTmr(allocator.TotalSize() - 4, 8)
		== VramRangeStatus::OutOfRange);
	assert(allocator.Allocate(4096, 3, &offset)
		== VramRangeStatus::InvalidArgument);
	assert(allocator.Allocate(allocator.TotalSize() + 1, 4096, &offset)
		== VramRangeStatus::OutOfMemory);
	assert(allocator.Free(123, 4096) == VramRangeStatus::NotAllocated);

	return 0;
}
