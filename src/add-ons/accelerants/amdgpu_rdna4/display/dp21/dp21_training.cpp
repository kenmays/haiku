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
	const uint32_t unitUs = (dpcdValue & 0x80) != 0 ? 1000 : 2000;
	return ((uint32_t)interval + 1) * unitUs;
}


bool
DecodeDp21ChannelEqDelayUs(uint8_t dpcdValue, uint32_t* delayUs)
{
	if (delayUs == nullptr)
		return false;

	static const uint32_t kDelayByCodeUs[] = {
		400, 4000, 8000, 12000, 16000, 32000, 64000
	};
	const uint8_t code = dpcdValue & 0x7f;
	if (code >= sizeof(kDelayByCodeUs) / sizeof(kDelayByCodeUs[0]))
		return false;

	*delayUs = kDelayByCodeUs[code];
	return true;
}

namespace {

static Dp21UhbrTrainingResult
RunTrainingPhase(Dp21UhbrTrainingOps& ops, Dp21UhbrTrainingPattern pattern,
	uint8_t laneCount, uint32_t delayUs, uint8_t maxAttempts,
	bool (*isComplete)(const Dp21TrainingStatus&, uint8_t),
	Dp21UhbrTrainingResult failureResult)
{
	const Dp21UhbrOperationStatus patternStatus = ops.SetPattern(pattern);
	if (patternStatus != Dp21UhbrOperationStatus::Ok) {
		return patternStatus == Dp21UhbrOperationStatus::AuxError
			? Dp21UhbrTrainingResult::AuxError
			: Dp21UhbrTrainingResult::PhyError;
	}

	for (uint8_t attempt = 0; attempt < maxAttempts; ++attempt) {
		ops.DelayMicroseconds(delayUs);
		uint8_t rawStatus[kDp21LinkStatusSize] = {};
		const Dp21UhbrOperationStatus readStatus =
			ops.ReadLinkStatus(rawStatus);
		if (readStatus != Dp21UhbrOperationStatus::Ok) {
			return readStatus == Dp21UhbrOperationStatus::AuxError
				? Dp21UhbrTrainingResult::AuxError
				: Dp21UhbrTrainingResult::PhyError;
		}

		Dp21TrainingStatus status = {};
		const Dp21TrainingStatusCode decode = DecodeDp21TrainingStatus(
			rawStatus, laneCount, &status);
		if (decode == Dp21TrainingStatusCode::LinkTrainingFailed)
			return Dp21UhbrTrainingResult::SinkReportedFailure;
		if (decode != Dp21TrainingStatusCode::Ok)
			return Dp21UhbrTrainingResult::InvalidArgument;
		if (isComplete(status, laneCount))
			return Dp21UhbrTrainingResult::Success;

		for (uint8_t lane = 0; lane < laneCount; ++lane) {
			const uint8_t preset = status.requestedFfePreset[lane];
			if (!ops.IsLaneFfePresetSupported(lane, preset))
				return Dp21UhbrTrainingResult::FfePresetUnsupported;
			const Dp21UhbrOperationStatus setStatus =
				ops.SetLaneFfePreset(lane, preset);
			if (setStatus != Dp21UhbrOperationStatus::Ok) {
				return setStatus == Dp21UhbrOperationStatus::AuxError
					? Dp21UhbrTrainingResult::AuxError
					: Dp21UhbrTrainingResult::PhyError;
			}
		}
	}

	return failureResult;
}

} // anonymous namespace


Dp21UhbrTrainingResult
TrainDp21UhbrLink(Dp21UhbrTrainingOps& ops, uint8_t laneCount,
	uint32_t channelEqDelayUs, uint8_t maxAttemptsPerPhase)
{
	if ((laneCount != 1 && laneCount != 2 && laneCount != 4)
		|| channelEqDelayUs == 0 || maxAttemptsPerPhase == 0) {
		return Dp21UhbrTrainingResult::InvalidArgument;
	}

	Dp21UhbrTrainingResult result = RunTrainingPhase(ops,
		Dp21UhbrTrainingPattern::Tps1, laneCount, 100,
		maxAttemptsPerPhase, IsDp21UhbrClockRecoveryComplete,
		Dp21UhbrTrainingResult::ClockRecoveryFailed);
	if (result != Dp21UhbrTrainingResult::Success)
		goto cleanup;

	result = RunTrainingPhase(ops, Dp21UhbrTrainingPattern::Tps2,
		laneCount, channelEqDelayUs, maxAttemptsPerPhase,
		IsDp21UhbrChannelEqualizationComplete,
		Dp21UhbrTrainingResult::ChannelEqualizationFailed);
	if (result != Dp21UhbrTrainingResult::Success)
		goto cleanup;

	result = RunTrainingPhase(ops, Dp21UhbrTrainingPattern::Tps2Cds,
		laneCount, channelEqDelayUs, maxAttemptsPerPhase,
		IsDp21UhbrCdsComplete,
		Dp21UhbrTrainingResult::CdsFailed);

cleanup:
	const Dp21UhbrOperationStatus cleanupStatus =
		ops.SetPattern(Dp21UhbrTrainingPattern::Disabled);
	if (cleanupStatus != Dp21UhbrOperationStatus::Ok
		&& result == Dp21UhbrTrainingResult::Success) {
		return cleanupStatus == Dp21UhbrOperationStatus::AuxError
			? Dp21UhbrTrainingResult::AuxError
			: Dp21UhbrTrainingResult::PhyError;
	}
	return result;
}

} // namespace amdgpu_rdna4
