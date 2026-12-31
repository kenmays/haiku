#include "frl_training.h"

namespace amdgpu_rdna4 {

namespace {

static bool
IsThreeLaneRate(ScdcFrlRate rate)
{
	return rate == ScdcFrlRate::Rate3G3L
		|| rate == ScdcFrlRate::Rate6G3L;
}


static bool
HasFfeRequest(const uint8_t requests[4], uint8_t laneCount)
{
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (requests[lane] == 0x0e)
			return true;
	}
	return false;
}


static bool
RequestsLowerRate(const uint8_t requests[4], uint8_t laneCount)
{
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (requests[lane] == 0x0f)
			return true;
	}
	return false;
}


static bool
AllLanesDone(const uint8_t requests[4], uint8_t laneCount)
{
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (requests[lane] != 0)
			return false;
	}
	return true;
}


static bool
HasSpecialNoPatternRequest(const uint8_t requests[4], uint8_t laneCount)
{
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (requests[lane] == 0x03)
			return true;
	}
	return false;
}


static void
BestEffortCleanup(ScdcChannel& scdc, FrlTrainingPhyOps& phy)
{
	phy.DisableTrainingPatterns();
	(void)scdc.ConfigureFrl(ScdcFrlRate::Off, 0);
}

} // anonymous namespace


FrlTrainingResult
TrainHdmiFrlLink(ScdcChannel& scdc, FrlTrainingPhyOps& phy,
	ScdcFrlRate rate, uint8_t maxFfeLevel, uint32_t maxReadyPolls,
	uint32_t maxUpdatePolls, uint32_t pollIntervalUs)
{
	const uint8_t rateCode = (uint8_t)rate;
	if (rateCode == 0 || rateCode > (uint8_t)ScdcFrlRate::Rate12G4L
		|| maxFfeLevel > 0x0f || maxReadyPolls == 0
		|| maxUpdatePolls == 0 || pollIntervalUs == 0) {
		return FrlTrainingResult::InvalidArgument;
	}

	const uint8_t laneCount = IsThreeLaneRate(rate) ? 3 : 4;
	uint8_t sinkVersion = 0;
	if (scdc.ConfigureFrl(ScdcFrlRate::Off, 0) != ScdcStatus::Ok
		|| scdc.ReadSinkVersion(&sinkVersion) != ScdcStatus::Ok) {
		return FrlTrainingResult::ScdcError;
	}
	if (sinkVersion == 0)
		return FrlTrainingResult::SinkNotSupported;
	if (sinkVersion == 1
		&& scdc.WriteSourceVersion(1) != ScdcStatus::Ok) {
		return FrlTrainingResult::ScdcError;
	}

	ScdcStatusFlags status = {};
	bool ready = false;
	for (uint32_t poll = 0; poll < maxReadyPolls; ++poll) {
		if (scdc.ReadFrlStatus(&status) != ScdcStatus::Ok) {
			BestEffortCleanup(scdc, phy);
			return FrlTrainingResult::ScdcError;
		}
		if (status.fltReady) {
			ready = true;
			break;
		}
		phy.DelayMicroseconds(pollIntervalUs);
	}
	if (!ready) {
		BestEffortCleanup(scdc, phy);
		return FrlTrainingResult::SinkNotReady;
	}

	if (scdc.ConfigureFrl(rate, maxFfeLevel) != ScdcStatus::Ok) {
		BestEffortCleanup(scdc, phy);
		return FrlTrainingResult::ScdcError;
	}

	uint8_t currentFfe = 0;
	uint8_t previousPatterns[4] = {0, 0, 0, 0};
	bool havePatterns = false;

	for (uint32_t poll = 0; poll < maxUpdatePolls; ++poll) {
		uint8_t updateFlags = 0;
		if (scdc.ReadUpdateFlags(&updateFlags) != ScdcStatus::Ok) {
			BestEffortCleanup(scdc, phy);
			return FrlTrainingResult::ScdcError;
		}
		if ((updateFlags & kScdcUpdateFltUpdate) == 0) {
			phy.DelayMicroseconds(pollIntervalUs);
			continue;
		}

		uint8_t requests[4] = {};
		if (scdc.ReadLtpRequests(requests) != ScdcStatus::Ok
			|| scdc.ClearUpdateFlags(kScdcUpdateFltUpdate)
				!= ScdcStatus::Ok) {
			BestEffortCleanup(scdc, phy);
			return FrlTrainingResult::ScdcError;
		}

		if (laneCount == 3)
			requests[3] = 0;

		if (HasSpecialNoPatternRequest(requests, laneCount))
			continue;

		if (AllLanesDone(requests, laneCount)) {
			phy.DisableTrainingPatterns();
			return FrlTrainingResult::Success;
		}

		if (RequestsLowerRate(requests, laneCount)) {
			BestEffortCleanup(scdc, phy);
			return FrlTrainingResult::NeedsLowerRate;
		}

		if (HasFfeRequest(requests, laneCount)) {
			if (!havePatterns || maxFfeLevel == 0) {
				BestEffortCleanup(scdc, phy);
				return FrlTrainingResult::NeedsLowerRate;
			}
			currentFfe++;
			if (currentFfe > maxFfeLevel)
				currentFfe = 0;
			if (!phy.SetFfeLevel(currentFfe)
				|| !phy.SetTrainingPatterns(previousPatterns)) {
				BestEffortCleanup(scdc, phy);
				return FrlTrainingResult::PhyError;
			}
			continue;
		}

		uint8_t patterns[4] = {};
		for (uint8_t lane = 0; lane < laneCount; ++lane) {
			if (requests[lane] == 0 || requests[lane] > 0x0d) {
				BestEffortCleanup(scdc, phy);
				return FrlTrainingResult::PhyError;
			}
			patterns[lane] = requests[lane] - 1;
		}
		if (laneCount == 3)
			patterns[3] = 0;

		if (!phy.SetTrainingPatterns(patterns)) {
			BestEffortCleanup(scdc, phy);
			return FrlTrainingResult::PhyError;
		}
		for (uint8_t lane = 0; lane < 4; ++lane)
			previousPatterns[lane] = patterns[lane];
		havePatterns = true;
	}

	BestEffortCleanup(scdc, phy);
	return FrlTrainingResult::UpdateTimeout;
}

} // namespace amdgpu_rdna4
