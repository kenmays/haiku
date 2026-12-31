/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_dma_layout.h"

#include <limits>

namespace amd::rdna4 {

bool
CalculatePspDmaLayout(uint64_t busBase, size_t allocationSize,
	size_t stagingSize, PspDmaLayout* layout)
{
	constexpr uint64_t kAlignment = 1ULL << 20;
	if (layout == nullptr || busBase == 0 || allocationSize == 0
		|| stagingSize == 0 || stagingSize > allocationSize)
		return false;
	if (busBase > std::numeric_limits<uint64_t>::max() - (kAlignment - 1))
		return false;

	const uint64_t aligned = (busBase + kAlignment - 1) & ~(kAlignment - 1);
	const uint64_t delta = aligned - busBase;
	if (delta > allocationSize)
		return false;
	const size_t offset = static_cast<size_t>(delta);
	if (offset > allocationSize || stagingSize > allocationSize - offset)
		return false;
	if ((aligned & (kAlignment - 1)) != 0
		|| (aligned >> 20) > std::numeric_limits<uint32_t>::max())
		return false;

	layout->alignedBusAddress = aligned;
	layout->offset = offset;
	layout->addressInMiB = static_cast<uint32_t>(aligned >> 20);
	return true;
}

} // namespace amd::rdna4
