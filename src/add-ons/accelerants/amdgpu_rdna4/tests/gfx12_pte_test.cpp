/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "../kernel/gfx12_pte.h"

#include <cassert>
#include <cstdint>

using amd::rdna4::EncodeGfx12Pte;
using amd::rdna4::IsGfx12_0PteFormatSupported;
using amd::rdna4::Gfx12MemoryType;
using amd::rdna4::Gfx12PteAttributes;

int
main()
{
	assert(IsGfx12_0PteFormatSupported(12, 0, 0));
	assert(IsGfx12_0PteFormatSupported(12, 0, 1));
	assert(!IsGfx12_0PteFormatSupported(12, 0, 2));
	assert(!IsGfx12_0PteFormatSupported(12, 1, 0));
	assert(!IsGfx12_0PteFormatSupported(11, 0, 0));

	const Gfx12PteAttributes systemPage = {
		Gfx12MemoryType::Uncached, true, true, true, true, true, false
	};
	uint64_t pte = 0;
	assert(EncodeGfx12Pte(0x12345000, systemPage, &pte));
	const uint64_t expected = 0x12345000ULL | (3ULL << 54)
		| (1ULL << 63) | (1ULL << 6) | (1ULL << 5)
		| (1ULL << 2) | (1ULL << 1) | 1ULL;
	assert(pte == expected);

	const Gfx12PteAttributes localPage = {
		Gfx12MemoryType::NonCached, true, false, false, true, false, true
	};
	assert(EncodeGfx12Pte(0x1000, localPage, &pte));
	assert(pte == (0x1000ULL | (1ULL << 63) | (1ULL << 4)
		| (1ULL << 5) | 1ULL));

	const uint64_t lastPage = (1ULL << 44) - 4096;
	assert(EncodeGfx12Pte(lastPage, systemPage, &pte));
	assert(!EncodeGfx12Pte(1, systemPage, &pte));
	assert(!EncodeGfx12Pte(1ULL << 44, systemPage, &pte));
	assert(!EncodeGfx12Pte(0, systemPage, nullptr));

	Gfx12PteAttributes invalidType = systemPage;
	invalidType.memoryType = static_cast<Gfx12MemoryType>(1);
	assert(!EncodeGfx12Pte(0, invalidType, &pte));

	Gfx12PteAttributes noAccess = systemPage;
	noAccess.readable = false;
	noAccess.writable = false;
	assert(!EncodeGfx12Pte(0, noAccess, &pte));
	return 0;
}
