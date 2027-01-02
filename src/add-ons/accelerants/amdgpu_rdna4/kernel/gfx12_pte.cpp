/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "gfx12_pte.h"

namespace amd::rdna4 {

namespace {

constexpr uint64_t kPageSize = 4096;
constexpr uint64_t kDmaAddressLimit = 1ULL << 44;
constexpr uint64_t kPteAddressMask = 0x0000fffffffff000ULL;

constexpr uint64_t kValid = 1ULL << 0;
constexpr uint64_t kSystem = 1ULL << 1;
constexpr uint64_t kSnooped = 1ULL << 2;
constexpr uint64_t kExecutable = 1ULL << 4;
constexpr uint64_t kReadable = 1ULL << 5;
constexpr uint64_t kWritable = 1ULL << 6;
constexpr uint64_t kMemoryTypeShift = 54;
constexpr uint64_t kMemoryTypeMask = 3ULL << kMemoryTypeShift;
constexpr uint64_t kIsPte = 1ULL << 63;

} // namespace


bool
IsGfx12_0PteFormatSupported(uint8_t major, uint8_t minor, uint8_t revision)
{
	return major == 12 && minor == 0 && revision <= 1;
}


bool
EncodeGfx12Pte(uint64_t dmaAddress,
	const Gfx12PteAttributes& attributes, uint64_t* pte)
{
	if (pte == nullptr || (dmaAddress & (kPageSize - 1)) != 0
		|| dmaAddress >= kDmaAddressLimit
		|| (dmaAddress & ~kPteAddressMask) != 0
		|| (attributes.memoryType != Gfx12MemoryType::NonCached
			&& attributes.memoryType != Gfx12MemoryType::Uncached)
		|| (attributes.valid && !attributes.readable
			&& !attributes.writable)) {
		return false;
	}

	uint64_t value = dmaAddress & kPteAddressMask;
	value |= (static_cast<uint64_t>(attributes.memoryType)
		<< kMemoryTypeShift) & kMemoryTypeMask;
	value |= kIsPte;

	if (attributes.valid)
		value |= kValid;
	if (attributes.system)
		value |= kSystem;
	if (attributes.snooped)
		value |= kSnooped;
	if (attributes.executable)
		value |= kExecutable;
	if (attributes.readable)
		value |= kReadable;
	if (attributes.writable)
		value |= kWritable;

	*pte = value;
	return true;
}

} // namespace amd::rdna4
