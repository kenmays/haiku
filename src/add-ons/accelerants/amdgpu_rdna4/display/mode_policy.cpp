#include "mode_policy.h"

namespace amdgpu_rdna4 {

namespace {

static uint32_t
CalculateRefreshMilliHz(const EdidDetailedTiming& timing)
{
	const uint64_t horizontalTotal = (uint64_t)timing.horizontalActive
		+ timing.horizontalBlanking;
	const uint64_t verticalTotal = (uint64_t)timing.verticalActive
		+ timing.verticalBlanking;
	if (horizontalTotal == 0 || verticalTotal == 0)
		return 0;

	uint64_t numerator = (uint64_t)timing.pixelClockKHz * 1000000ULL;
	if (timing.interlaced)
		numerator *= 2;
	const uint64_t refresh = numerator / (horizontalTotal * verticalTotal);
	return refresh > UINT32_MAX ? UINT32_MAX : (uint32_t)refresh;
}


static bool
IsPreferredOrder(const DisplayMode& left, const DisplayMode& right)
{
	if (left.timing.preferred != right.timing.preferred)
		return left.timing.preferred;

	const uint64_t leftArea = (uint64_t)left.timing.horizontalActive
		* left.timing.verticalActive;
	const uint64_t rightArea = (uint64_t)right.timing.horizontalActive
		* right.timing.verticalActive;
	if (leftArea != rightArea)
		return leftArea > rightArea;

	return left.refreshMilliHz > right.refreshMilliHz;
}


static bool
IsSameMode(const DisplayMode& left, const DisplayMode& right)
{
	const EdidDetailedTiming& a = left.timing;
	const EdidDetailedTiming& b = right.timing;
	return a.pixelClockKHz == b.pixelClockKHz
		&& a.horizontalActive == b.horizontalActive
		&& a.horizontalBlanking == b.horizontalBlanking
		&& a.horizontalSyncOffset == b.horizontalSyncOffset
		&& a.horizontalSyncWidth == b.horizontalSyncWidth
		&& a.verticalActive == b.verticalActive
		&& a.verticalBlanking == b.verticalBlanking
		&& a.verticalSyncOffset == b.verticalSyncOffset
		&& a.verticalSyncWidth == b.verticalSyncWidth
		&& a.interlaced == b.interlaced;
}

} // anonymous namespace


ModePolicyStatus
SelectDisplayModes(const EdidInfo& edid,
	const DisplayModeConstraints& constraints, DisplayModeList* modes)
{
	if (modes == nullptr || edid.detailedTimingCount > kEdidMaxDetailedTimings)
		return ModePolicyStatus::InvalidArgument;

	DisplayModeList selected = {};
	for (size_t i = 0; i < edid.detailedTimingCount; ++i) {
		const EdidDetailedTiming& timing = edid.detailedTimings[i];
		if (timing.pixelClockKHz == 0 || timing.horizontalActive == 0
			|| timing.verticalActive == 0 || timing.horizontalBlanking == 0
			|| timing.verticalBlanking == 0) {
			continue;
		}
		if (!constraints.allowInterlaced && timing.interlaced)
			continue;
		if (constraints.maxPixelClockKHz != 0
			&& timing.pixelClockKHz > constraints.maxPixelClockKHz) {
			continue;
		}
		if (constraints.maxHorizontalActive != 0
			&& timing.horizontalActive > constraints.maxHorizontalActive) {
			continue;
		}
		if (constraints.maxVerticalActive != 0
			&& timing.verticalActive > constraints.maxVerticalActive) {
			continue;
		}

		DisplayMode candidate = {};
		candidate.timing = timing;
		candidate.refreshMilliHz = CalculateRefreshMilliHz(timing);
		if (candidate.refreshMilliHz == 0)
			continue;
		if (constraints.minRefreshMilliHz != 0
			&& candidate.refreshMilliHz < constraints.minRefreshMilliHz) {
			continue;
		}
		if (constraints.maxRefreshMilliHz != 0
			&& candidate.refreshMilliHz > constraints.maxRefreshMilliHz) {
			continue;
		}

		bool duplicate = false;
		for (size_t j = 0; j < selected.count; ++j) {
			if (IsSameMode(selected.modes[j], candidate)) {
				if (candidate.timing.preferred)
					selected.modes[j].timing.preferred = true;
				duplicate = true;
				break;
			}
		}
		if (duplicate)
			continue;

		if (selected.count >= kEdidMaxDetailedTimings)
			return ModePolicyStatus::InvalidArgument;
		selected.modes[selected.count++] = candidate;
	}

	if (selected.count == 0)
		return ModePolicyStatus::NoUsableModes;

	// Stable insertion sort keeps EDID order for equal-priority modes.
	for (size_t i = 1; i < selected.count; ++i) {
		DisplayMode candidate = selected.modes[i];
		size_t j = i;
		while (j > 0 && IsPreferredOrder(candidate, selected.modes[j - 1])) {
			selected.modes[j] = selected.modes[j - 1];
			--j;
		}
		selected.modes[j] = candidate;
	}

	*modes = selected;
	return ModePolicyStatus::Ok;
}

} // namespace amdgpu_rdna4
