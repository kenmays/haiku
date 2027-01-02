/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "../kernel/gtt_dma_mapping.h"

#include <cassert>
#include <cstdint>

using amd::rdna4::GttDmaSegment;
using amd::rdna4::GttPhysicalSegment;
using amd::rdna4::BuildGttDmaSegments;
using amd::rdna4::ValidateGttDmaSegments;

static uint64_t
TranslateIdentity(uint64_t physicalAddress, void* context)
{
	const uint64_t bias = *static_cast<uint64_t*>(context);
	return physicalAddress + bias;
}

static uint64_t
TranslateNonLinear(uint64_t physicalAddress, void*)
{
	return physicalAddress + ((physicalAddress & 0xfff) == 0xfff
		? 0x200000 : 0x100000);
}

static uint64_t
TranslateZero(uint64_t, void*)
{
	return 0;
}

static uint64_t
TranslateSplit(uint64_t physicalAddress, void*)
{
	return physicalAddress < 0x2000
		? physicalAddress + 0x100000
		: physicalAddress + 0x200000;
}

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

	const GttPhysicalSegment physical[] = {
		{0x4000, 0x2000}, {0x8000, 0x2000}
	};
	GttDmaSegment translated[4] = {};
	size_t translatedCount = 0;
	uint64_t bias = 0x100000;
	assert(BuildGttDmaSegments(physical, 2, kPage, 44,
		TranslateIdentity, &bias, translated, 4, &translatedCount));
	assert(translatedCount == 2);
	assert(translated[0].dmaAddress == 0x104000);
	assert(translated[0].size == 0x2000);
	assert(translated[1].dmaAddress == 0x108000);
	assert(translated[1].size == 0x2000);

	const GttPhysicalSegment adjacentPhysical[] = {{0, 0x4000}};
	assert(BuildGttDmaSegments(adjacentPhysical, 1, kPage, 44,
		TranslateSplit, nullptr, translated, 4, &translatedCount));
	assert(translatedCount == 2);
	assert(translated[0].dmaAddress == 0x100000);
	assert(translated[0].size == 0x2000);
	assert(translated[1].dmaAddress == 0x202000);
	assert(translated[1].size == 0x2000);

	assert(!BuildGttDmaSegments(physical, 2, kPage, 44,
		TranslateIdentity, &bias, translated, 1, &translatedCount));
	assert(translatedCount == 0);
	const GttPhysicalSegment unalignedPhysical[] = {{0x4001, kPage}};
	assert(!BuildGttDmaSegments(unalignedPhysical, 1, kPage, 44,
		TranslateIdentity, &bias, translated, 4, &translatedCount));
	assert(!BuildGttDmaSegments(physical, 2, kPage, 44,
		TranslateNonLinear, nullptr, translated, 4, &translatedCount));
	assert(!BuildGttDmaSegments(physical, 2, kPage, 44,
		TranslateZero, nullptr, translated, 4, &translatedCount));
	assert(!BuildGttDmaSegments(physical, 2, kPage, 44,
		nullptr, &bias, translated, 4, &translatedCount));
	assert(!BuildGttDmaSegments(physical, 2, kPage, 44,
		TranslateIdentity, &bias, nullptr, 4, &translatedCount));
	return 0;
}
