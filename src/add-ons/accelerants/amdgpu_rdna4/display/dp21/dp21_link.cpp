#include "dp21_link.h"

#include <stddef.h>

namespace amdgpu_rdna4 {

namespace {

struct Rate {
	uint8_t mask;
};

static const Rate kRates[] = {
	{Uhbr10},
	{Uhbr13_5},
	{Uhbr20}
};

} // anonymous namespace


Dp21LinkStatus
SelectDp21Link(const Dp21Capabilities& capabilities,
	uint8_t sourceLaneCount, uint8_t sinkLaneCount,
	uint64_t requiredPayloadBps, Dp21LinkConfig* selected)
{
	if (selected == nullptr || requiredPayloadBps == 0
		|| (sourceLaneCount != 1 && sourceLaneCount != 2
			&& sourceLaneCount != 4)
		|| (sinkLaneCount != 1 && sinkLaneCount != 2
			&& sinkLaneCount != 4)) {
		return Dp21LinkStatus::InvalidArgument;
	}

	const uint8_t maxLanes = sourceLaneCount < sinkLaneCount
		? sourceLaneCount : sinkLaneCount;
	if (capabilities.usableRates == 0)
		return Dp21LinkStatus::NoUsableRate;

	for (size_t r = 0; r < sizeof(kRates) / sizeof(kRates[0]); ++r) {
		if ((capabilities.usableRates & kRates[r].mask) == 0)
			continue;

		const uint64_t perLane = GetUhbrLineCodedCapacity(kRates[r].mask);
		for (uint8_t lanes = 1; lanes <= maxLanes; lanes *= 2) {
			const uint64_t capacity = perLane * lanes;
			if (capacity >= requiredPayloadBps) {
				selected->laneCount = lanes;
				selected->rateMaskBit = kRates[r].mask;
				selected->lineCodedCapacityBps = capacity;
				return Dp21LinkStatus::Ok;
			}
		}
	}

	return Dp21LinkStatus::InsufficientBandwidth;
}

} // namespace amdgpu_rdna4
