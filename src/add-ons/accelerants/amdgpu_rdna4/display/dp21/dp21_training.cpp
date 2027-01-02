#include "dp21_training.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kLaneSymbolLocked = 1 << 2;
static const uint8_t kLaneChannelEqDone = 1 << 1;
static const uint8_t kEqInterlaneAlignDone = 1 << 2;
static const uint8_t kCdsInterlaneAlignDone = 1 << 3;
static const uint8_t kLinkTrainingFailed = 1 << 4;
static const uint8_t kDp21UhbrMaxTrainingAttempts = 20;
static const uint32_t kDp21UhbrLaneEqTimeoutUs = 450000;
static const uint32_t kDp21UhbrCdsTimeoutUs = 20000;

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
	if (laneCount != 1 && laneCount != 2 && laneCount != 4)
		return false;
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (!status.laneChannelEqDone[lane])
			return false;
	}
	return true;
}


bool
IsDp21UhbrInterlaneAlignComplete(const Dp21TrainingStatus& status)
{
	return status.eqInterlaneAlignDone;
}


bool
IsDp21UhbrCdsComplete(const Dp21TrainingStatus& status, uint8_t laneCount)
{
	if (laneCount != 1 && laneCount != 2 && laneCount != 4)
		return false;
	if (!status.eqInterlaneAlignDone || !status.cdsInterlaneAlignDone)
		return false;
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (!status.laneSymbolLocked[lane])
			return false;
	}
	return true;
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
MapOperationError(Dp21UhbrOperationStatus status)
{
	return status == Dp21UhbrOperationStatus::AuxError
		? Dp21UhbrTrainingResult::AuxError
		: Dp21UhbrTrainingResult::PhyError;
}


static Dp21UhbrTrainingResult
ReadTrainingStatus(Dp21UhbrTrainingOps& ops, uint8_t laneCount,
	Dp21TrainingStatus* status)
{
	uint8_t rawStatus[kDp21LinkStatusSize] = {};
	const Dp21UhbrOperationStatus readStatus = ops.ReadLinkStatus(rawStatus);
	if (readStatus != Dp21UhbrOperationStatus::Ok)
		return MapOperationError(readStatus);

	const Dp21TrainingStatusCode decode = DecodeDp21TrainingStatus(
		rawStatus, laneCount, status);
	if (decode == Dp21TrainingStatusCode::LinkTrainingFailed)
		return Dp21UhbrTrainingResult::SinkReportedFailure;
	if (decode != Dp21TrainingStatusCode::Ok)
		return Dp21UhbrTrainingResult::InvalidArgument;
	return Dp21UhbrTrainingResult::Success;
}


static Dp21UhbrTrainingResult
ApplyRequestedFfePresets(Dp21UhbrTrainingOps& ops,
	const Dp21TrainingStatus& status, uint8_t laneCount)
{
	uint8_t presets[kDp21LaneCountMax] = {};
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		presets[lane] = status.requestedFfePreset[lane];
		if (!ops.IsLaneFfePresetSupported(lane, presets[lane]))
			return Dp21UhbrTrainingResult::FfePresetUnsupported;
	}
	const Dp21UhbrOperationStatus setStatus =
		ops.SetLaneFfePresets(presets, laneCount);
	return setStatus == Dp21UhbrOperationStatus::Ok
		? Dp21UhbrTrainingResult::Success : MapOperationError(setStatus);
}


static Dp21UhbrTrainingResult
SetTrainingPattern(Dp21UhbrTrainingOps& ops,
	Dp21UhbrTrainingPattern pattern)
{
	const Dp21UhbrOperationStatus status = ops.SetPattern(pattern);
	return status == Dp21UhbrOperationStatus::Ok
		? Dp21UhbrTrainingResult::Success : MapOperationError(status);
}

} // anonymous namespace


Dp21UhbrTrainingResult
TrainDp21UhbrLink(Dp21UhbrTrainingOps& ops, uint8_t laneCount,
	uint8_t maxAttemptsPerPhase)
{
	if ((laneCount != 1 && laneCount != 2 && laneCount != 4)
		|| maxAttemptsPerPhase == 0
		|| maxAttemptsPerPhase > kDp21UhbrMaxTrainingAttempts) {
		return Dp21UhbrTrainingResult::InvalidArgument;
	}

	uint32_t auxIntervalUs = 0;
	uint32_t laneEqElapsedUs = 0;
	Dp21UhbrTrainingResult result = SetTrainingPattern(ops,
		Dp21UhbrTrainingPattern::Tps1);
	if (result != Dp21UhbrTrainingResult::Success)
		goto cleanup;

	// Read AUX_RD_INTERVAL and the initial sink FFE requests while TPS1 is
	// active. Keep that interval for the first TPS2 status poll.
	{
		const Dp21UhbrOperationStatus initialIntervalStatus =
			ops.ReadTrainingAuxIntervalUs(&auxIntervalUs);
		if (initialIntervalStatus != Dp21UhbrOperationStatus::Ok) {
			result = MapOperationError(initialIntervalStatus);
			goto cleanup;
		}
		if (auxIntervalUs == 0) {
			result = Dp21UhbrTrainingResult::InvalidArgument;
			goto cleanup;
		}
		Dp21TrainingStatus status = {};
		result = ReadTrainingStatus(ops, laneCount, &status);
		if (result != Dp21UhbrTrainingResult::Success)
			goto cleanup;
		result = ApplyRequestedFfePresets(ops, status, laneCount);
		if (result != Dp21UhbrTrainingResult::Success)
			goto cleanup;
	}

	result = SetTrainingPattern(ops, Dp21UhbrTrainingPattern::Tps2);
	if (result != Dp21UhbrTrainingResult::Success)
		goto cleanup;

	// LANEx_EQ_DONE and EQ interlane alignment share the 450ms sequence budget.
	// Poll using the sink AUX_RD_INTERVAL. Refresh the interval immediately
	// before each subsequent FFE update.
	{

		bool laneEqDone = false;
		for (uint8_t attempt = 0; attempt < maxAttemptsPerPhase; ++attempt) {
			if (auxIntervalUs == 0) {
				result = Dp21UhbrTrainingResult::InvalidArgument;
				goto cleanup;
			}
			if (auxIntervalUs > kDp21UhbrLaneEqTimeoutUs - laneEqElapsedUs) {
				result = Dp21UhbrTrainingResult::TrainingTimeout;
				goto cleanup;
			}
			laneEqElapsedUs += auxIntervalUs;
			ops.DelayMicroseconds(auxIntervalUs);
			Dp21TrainingStatus status = {};
			result = ReadTrainingStatus(ops, laneCount, &status);
			if (result != Dp21UhbrTrainingResult::Success)
				goto cleanup;
			if (IsDp21UhbrChannelEqualizationComplete(status, laneCount)) {
				laneEqDone = true;
				break;
			}
			if (attempt + 1 == maxAttemptsPerPhase)
				break;
			const Dp21UhbrOperationStatus nextIntervalStatus =
				ops.ReadTrainingAuxIntervalUs(&auxIntervalUs);
			if (nextIntervalStatus != Dp21UhbrOperationStatus::Ok) {
				result = MapOperationError(nextIntervalStatus);
				goto cleanup;
			}
			result = ApplyRequestedFfePresets(ops, status, laneCount);
			if (result != Dp21UhbrTrainingResult::Success)
				goto cleanup;
		}
		if (!laneEqDone) {
			result = Dp21UhbrTrainingResult::ChannelEqualizationFailed;
			goto cleanup;
		}
	}

	// Interlane alignment is a distinct wait after all lanes report EQ_DONE.
	{
		bool aligned = false;
		for (uint8_t attempt = 0; attempt < maxAttemptsPerPhase; ++attempt) {
			Dp21TrainingStatus status = {};
			result = ReadTrainingStatus(ops, laneCount, &status);
			if (result != Dp21UhbrTrainingResult::Success)
				goto cleanup;
			if (IsDp21UhbrInterlaneAlignComplete(status)) {
				aligned = true;
				break;
			}
			if (attempt + 1 < maxAttemptsPerPhase) {
				if (2000 > kDp21UhbrLaneEqTimeoutUs - laneEqElapsedUs) {
					result = Dp21UhbrTrainingResult::TrainingTimeout;
					goto cleanup;
				}
				laneEqElapsedUs += 2000;
				ops.DelayMicroseconds(2000);
			}
		}
		if (!aligned) {
			result = Dp21UhbrTrainingResult::ChannelEqualizationFailed;
			goto cleanup;
		}
	}

	result = SetTrainingPattern(ops, Dp21UhbrTrainingPattern::Tps2Cds);
	if (result != Dp21UhbrTrainingResult::Success)
		goto cleanup;

	// LANEx_CDS_DONE uses a 2ms polling interval.
	{
		uint32_t elapsedUs = 0;
		bool cdsDone = false;
		for (uint8_t attempt = 0; attempt < maxAttemptsPerPhase; ++attempt) {
			if (2000 > kDp21UhbrCdsTimeoutUs - elapsedUs) {
				result = Dp21UhbrTrainingResult::TrainingTimeout;
				goto cleanup;
			}
			elapsedUs += 2000;
			ops.DelayMicroseconds(2000);
			Dp21TrainingStatus status = {};
			result = ReadTrainingStatus(ops, laneCount, &status);
			if (result != Dp21UhbrTrainingResult::Success)
				goto cleanup;
			if (IsDp21UhbrCdsComplete(status, laneCount)) {
				cdsDone = true;
				break;
			}
		}
		result = cdsDone ? Dp21UhbrTrainingResult::Success
			: Dp21UhbrTrainingResult::CdsFailed;
	}

cleanup:
	// DCN401/transcoder cleanup expects TPS2 as the safe intermediate state
	// after a failed UHBR sequence before the sink training pattern is disabled.
	if (result != Dp21UhbrTrainingResult::Success)
		(void)SetTrainingPattern(ops, Dp21UhbrTrainingPattern::Tps2);
	const Dp21UhbrTrainingResult cleanupResult = SetTrainingPattern(ops,
		Dp21UhbrTrainingPattern::Disabled);
	if (cleanupResult != Dp21UhbrTrainingResult::Success
		&& result == Dp21UhbrTrainingResult::Success) {
		return cleanupResult;
	}
	const Dp21UhbrOperationStatus intraHopStatus =
		ops.WaitForIntraHopClear(500, 500000);
	if (intraHopStatus != Dp21UhbrOperationStatus::Ok
		&& result == Dp21UhbrTrainingResult::Success) {
		if (intraHopStatus == Dp21UhbrOperationStatus::AuxError)
			return Dp21UhbrTrainingResult::AuxError;
		if (intraHopStatus == Dp21UhbrOperationStatus::Timeout)
			return Dp21UhbrTrainingResult::IntraHopTimeout;
		return Dp21UhbrTrainingResult::PhyError;
	}
	return result;
}

} // namespace amdgpu_rdna4
