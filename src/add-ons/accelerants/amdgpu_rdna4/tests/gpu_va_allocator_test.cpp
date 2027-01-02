/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "../kernel/gpu_va_allocator.h"

#include <cassert>
#include <cstdint>
#include <limits>

using amd::rdna4::GpuVaAllocator;
using amd::rdna4::GpuVaRange;

int
main()
{
	GpuVaAllocator allocator;
	GpuVaRange freeRanges[8] = {};
	GpuVaRange allocations[8] = {};
	assert(!allocator.IsInitialized());
	assert(!allocator.Init(0x1000, 0x10000, nullptr, 8,
		allocations, 8));
	assert(allocator.Init(0x1000, 0x10000, freeRanges, 8,
		allocations, 8));
	assert(!allocator.Init(0x1000, 0x10000, freeRanges, 8,
		allocations, 8));

	uint64_t a = 0, b = 0, c = 0;
	assert(allocator.Allocate(0x2000, 0x1000, &a));
	assert(a == 0x1000);
	assert(allocator.Allocate(0x1000, 0x4000, &b));
	assert(b == 0x4000);
	assert(allocator.Allocate(0x1000, 0x1000, &c));
	assert(c == 0x3000);
	assert(!allocator.Allocate(0, 0x1000, &c));
	assert(!allocator.Allocate(0x1000, 3, &c));
	assert(!allocator.Allocate(0x1000, 0x1000, nullptr));

	assert(!allocator.Free(a, 0x1000));
	assert(!allocator.Free(a, 0x2000 - 1));
	assert(!allocator.Free(0xdead000, 0x1000));
	assert(allocator.Free(a, 0x2000));
	assert(!allocator.Free(a, 0x2000));
	assert(allocator.Free(c, 0x1000));
	assert(allocator.Free(b, 0x1000));

	uint64_t whole = 0;
	assert(allocator.Allocate(0x10000, 0x1000, &whole));
	assert(whole == 0x1000);
	assert(!allocator.Allocate(0x1000, 0x1000, &c));
	assert(allocator.Free(whole, 0x10000));

	GpuVaAllocator overflow;
	GpuVaRange overflowFree[2] = {};
	GpuVaRange overflowAllocations[2] = {};
	assert(!overflow.Init(UINT64_MAX - 0xfff, 0x2000, overflowFree, 2,
		overflowAllocations, 2));
	assert(!overflow.Init(0x1000, 0x1000, overflowFree, 0,
		overflowAllocations, 2));
	return 0;
}
