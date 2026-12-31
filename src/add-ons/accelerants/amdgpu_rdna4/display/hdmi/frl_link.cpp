#include "frl_link.h"

namespace amdgpu_rdna4 {

namespace {

struct FrlCandidate {
	uint8_t lanes;
	uint8_t rateGbps;
};

static const FrlCandidate kCandidates[] = {
	{3, 3},
	{3, 6},
	{4, 6},
	{4, 8},
	{4, 10},
	{4, 12}
};

static bool
IsStandardCandidate(uint8_t lanes, uint8_t rateGbps)
{
	for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i) {
		if (kCandidates[i].lanes == lanes
			&& kCandidates[i].rateGbps == rateGbps) {
			return true;
		}
	}
	return false;
}

} // anonymous namespace


bool
GetFrlLineCodedCapacity(const FrlConfig& config, uint64_t* capacityBps)
{
	if (capacityBps == nullptr || !IsStandardCandidate(
			config.laneCount, config.laneRateGbps)) {
		return false;
	}

	// FRL uses 16b/18b line coding. This is not the final video
	// payload budget: FEC and FRL packet overhead must be budgeted
	// by the caller before selecting a link configuration.
	const uint64_t rawBps = (uint64_t)config.laneCount
		* config.laneRateGbps * 1000000000ULL;

	*capacityBps = (rawBps / 18) * 16
		+ ((rawBps % 18) * 16) / 18;
	return true;
}


FrlStatus
SelectFrlConfig(const FrlCapabilities& source,
	const FrlCapabilities& sink, uint64_t requiredPayloadBps,
	FrlConfig* selected)
{
	if (selected == nullptr || requiredPayloadBps == 0)
		return FrlStatus::InvalidArgument;

	if (!source.supported || !sink.supported)
		return FrlStatus::Unsupported;

	const uint8_t maxLanes = source.maxLaneCount < sink.maxLaneCount
		? source.maxLaneCount : sink.maxLaneCount;
	const uint8_t maxRate = source.maxLaneRateGbps < sink.maxLaneRateGbps
		? source.maxLaneRateGbps : sink.maxLaneRateGbps;

	for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i) {
		const FrlCandidate& candidate = kCandidates[i];
		if (candidate.lanes > maxLanes || candidate.rateGbps > maxRate)
			continue;

		FrlConfig config = {candidate.lanes, candidate.rateGbps};
		uint64_t capacityBps;
		if (!GetFrlLineCodedCapacity(config, &capacityBps))
			continue;

		if (capacityBps >= requiredPayloadBps) {
			*selected = config;
			return FrlStatus::Ok;
		}
	}

	return FrlStatus::InsufficientBandwidth;
}

} // namespace amdgpu_rdna4
