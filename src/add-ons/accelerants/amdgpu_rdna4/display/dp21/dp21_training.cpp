#include "dp21_training.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kLaneSymbolLocked = 1 << 2;
static const uint8_t kLaneChannelEqDone = 1 << 1;
static const uint8_t kEqInterlaneAlignDone = 1 << 2;
static const uint8_t kCdsInterlaneAlignDone = 1 << 3;
static const uint8_t kLinkTrainingFailed = 1 << 4;

} // anonymous namespace


Dp21TrainingStatusCode
DecodeDp21TrainingStatus(const uint8_t* linkStatus, uint8_t laneCount,
	Dp21TrainingStatus* status)
{
	if (linkStatus == nullptr || status == nullptr
		|| (laneCount != 1 && laneCount != 2 && laneCount != 4)) {
		return Dp21TrainingStatusCode::InvalidArgument;
	}

	Dp21TrainingStatus decoded = {};
	decoded.linkTrainingFailed = (linkStatus[2] & kLinkTrainingFailed) != 0;
	decoded.eqInterlaneAlignDone =
		(linkStatus[2] & kEqInterlaneAlignDone) != 0;
	decoded.cdsInterlaneAlignDone =
		(linkStatus[2] & kCdsInterlaneAlignDone) != 0;

	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		const uint8_t packed = linkStatus[lane / 2];
		const uint8_t laneStatus = (packed >> ((lane & 1) * 4)) & 0x0f;
		decoded.laneSymbolLocked[lane] =
			(laneStatus & kLaneSymbolLocked) != 0;
		decoded.laneChannelEqDone[lane] =
			(laneStatus & kLaneChannelEqDone) != 0;

		const uint8_t request = linkStatus[4 + lane / 2];
		decoded.requestedFfePreset[lane] =
			(request >> ((lane & 1) * 4)) & 0x0f;
	}

	*status = decoded;
	return decoded.linkTrainingFailed
		? Dp21TrainingStatusCode::LinkTrainingFailed
		: Dp21TrainingStatusCode::Ok;
}


bool
IsDp21UhbrClockRecoveryComplete(const Dp21TrainingStatus& status,
	uint8_t laneCount)
{
	if (laneCount != 1 && laneCount != 2 && laneCount != 4)
		return false;
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (!status.laneSymbolLocked[lane])
			return false;
	}
	return true;
}


bool
IsDp21UhbrChannelEqualizationComplete(const Dp21TrainingStatus& status,
	uint8_t laneCount)
{
	if (!IsDp21UhbrClockRecoveryComplete(status, laneCount)
		|| !status.eqInterlaneAlignDone) {
		return false;
	}
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (!status.laneChannelEqDone[lane])
			return false;
	}
	return true;
}


bool
IsDp21UhbrCdsComplete(const Dp21TrainingStatus& status, uint8_t laneCount)
{
	return IsDp21UhbrChannelEqualizationComplete(status, laneCount)
		&& status.cdsInterlaneAlignDone;
}


uint32_t
DecodeDp21TrainingAuxIntervalUs(uint8_t dpcdValue)
{
	const uint8_t interval = dpcdValue & 0x7f;
	if (interval == 0 && (dpcdValue & 0x80) == 0)
		return 400;
	const uint32_t unitUs = (dpcdValue & 0x80) != 0 ? 1000 : 2000;
	return ((uint32_t)interval + 1) * unitUs;
}

} // namespace amdgpu_rdna4
