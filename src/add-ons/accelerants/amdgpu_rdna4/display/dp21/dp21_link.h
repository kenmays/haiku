#ifndef HAIKU_AMDGPU_RDNA4_DP21_LINK_H
#define HAIKU_AMDGPU_RDNA4_DP21_LINK_H

#include "dp21_caps.h"

namespace amdgpu_rdna4 {

struct Dp21LinkConfig {
	uint8_t laneCount;
	uint8_t rateMaskBit;
	uint64_t lineCodedCapacityBps;
};

enum class Dp21LinkStatus : uint8_t {
	Ok,
	InvalidArgument,
	NoUsableRate,
	InsufficientBandwidth
};

// requiredPayloadBps must already account for FEC, framing, stream
// allocation and engineering margin. This helper only applies 128b/132b.
Dp21LinkStatus SelectDp21Link(const Dp21Capabilities& capabilities,
	uint8_t sourceLaneCount, uint8_t sinkLaneCount,
	uint64_t requiredPayloadBps, Dp21LinkConfig* selected);

} // namespace amdgpu_rdna4

#endif
