/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "../kernel/gtt_dma_mapping.h"

#include <cassert>
#include <cstdint>

using amd::rdna4::GttDmaSegment;
using amd::rdna4::ValidateGttDmaSegments;

int
main()
{
	constexpr uint64_t kPage = 4096;
	const GttDmaSegment one[] = {{0x100000, 0x4000}};
	assert(ValidateGttDmaSegments(one, 1, 0x4000, kPage, 48, true));

	const GttDmaSegment adjacent[] = {
		{0x200000, 0x2000}, {0x202000, 0x2000}
	};
	assert(ValidateGttDmaSegments(adjacent, 2, 0x4000, kPage, 48, true));

	const GttDmaSegment scatter[] = {
		{0x300000, 0x2000}, {0x500000, 0x2000}
	};
	assert(ValidateGttDmaSegments(scatter, 2, 0x4000, kPage, 48, false));
	assert(!ValidateGttDmaSegments(scatter, 2, 0x4000, kPage, 48, true));

	const GttDmaSegment unaligned[] = {{0x300001, 0x1000}};
	assert(!ValidateGttDmaSegments(unaligned, 1, 0x1000, kPage, 48, false));
	const GttDmaSegment shortSegment[] = {{0x300000, 0x1001}};
	assert(!ValidateGttDmaSegments(shortSegment, 1, 0x1001, 1, 48, false));
	assert(!ValidateGttDmaSegments(shortSegment, 1, 0x1001, kPage, 48, false));

	const GttDmaSegment aboveWidth[] = {{0x100000000ULL, 0x1000}};
	assert(!ValidateGttDmaSegments(aboveWidth, 1, 0x1000, kPage, 32, false));
	const GttDmaSegment addressOverflow[] = {
		{UINT64_MAX - 0xfff, 0x2000}
	};
	assert(!ValidateGttDmaSegments(addressOverflow, 1, 0x2000, kPage, 64, false));

	assert(!ValidateGttDmaSegments(one, 1, 0x3000, kPage, 48, false));
	assert(!ValidateGttDmaSegments(nullptr, 0, 0x1000, kPage, 48, false));
	assert(!ValidateGttDmaSegments(one, 1, 0x4000, 0, 48, false));
	assert(!ValidateGttDmaSegments(one, 1, 0x4000, kPage, 0, false));
	assert(!ValidateGttDmaSegments(one, 1, 0x4000, kPage, 65, false));
	return 0;
}
