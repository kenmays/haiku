#include "../display/dp21/dp21_training.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeTrainingOps : public Dp21UhbrTrainingOps {
public:
	FakeTrainingOps()
		:
		fStatusIndex(0),
		fFailRead(false),
		fFailPattern(false),
		fFailFfe(false),
		fMaxFfePreset(15),
		fFfeWrites(0),
		fIntervalReads(0),
		fFailInterval(false),
		fAuxIntervalUs(1000),
		fDelayTotal(0),
		fPatternCount(0)
	{
		memset(fPatterns, 0, sizeof(fPatterns));
		memset(fStatuses, 0, sizeof(fStatuses));
	}

	Dp21UhbrOperationStatus ConfigureLink(const Dp21UhbrLinkConfig&)
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus DisableLink()
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus SetPattern(Dp21UhbrTrainingPattern pattern)
	{
		if (fFailPattern)
			return Dp21UhbrOperationStatus::PhyError;
		if (fPatternCount < 8)
			fPatterns[fPatternCount++] = pattern;
		return Dp21UhbrOperationStatus::Ok;
	}

	bool IsLaneFfePresetSupported(uint8_t, uint8_t preset) const
	{
		return preset <= fMaxFfePreset;
	}

	Dp21UhbrOperationStatus SetLaneFfePresets(const uint8_t*, uint8_t)
	{
		++fFfeWrites;
		return fFailFfe ? Dp21UhbrOperationStatus::PhyError
			: Dp21UhbrOperationStatus::Ok;
	}

	Dp21UhbrOperationStatus ReadLinkStatus(
		uint8_t status[kDp21LinkStatusSize])
	{
		if (fFailRead)
			return Dp21UhbrOperationStatus::AuxError;
		const uint8_t index = fStatusIndex < 3 ? fStatusIndex : 2;
		memcpy(status, fStatuses[index], kDp21LinkStatusSize);
		++fStatusIndex;
		return Dp21UhbrOperationStatus::Ok;
	}

	Dp21UhbrOperationStatus ReadTrainingAuxIntervalUs(uint32_t* delayUs)
	{
		if (delayUs == nullptr || fFailInterval)
			return Dp21UhbrOperationStatus::AuxError;
		*delayUs = fAuxIntervalUs;
		++fIntervalReads;
		return Dp21UhbrOperationStatus::Ok;
	}

	Dp21UhbrOperationStatus WaitForIntraHopClear(uint32_t, uint32_t)
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }

	uint8_t fStatuses[3][kDp21LinkStatusSize];
	Dp21UhbrTrainingPattern fPatterns[8];
	uint8_t fStatusIndex;
	bool fFailRead;
	bool fFailPattern;
	bool fFailFfe;
	uint8_t fMaxFfePreset;
	uint32_t fFfeWrites;
	uint32_t fIntervalReads;
	bool fFailInterval;
	uint32_t fAuxIntervalUs;
	uint32_t fDelayTotal;
	uint8_t fPatternCount;
};

int
main()
{
	uint8_t raw[kDp21LinkStatusSize] = {};
	// Four lanes: symbol lock on all lanes, channel EQ on all lanes.
	raw[0] = 0x66;
	raw[1] = 0x66;
	raw[2] = (1 << 2) | (1 << 3);
	raw[4] = 0x21;
	raw[5] = 0x43;

	Dp21TrainingStatus status = {};
	assert(DecodeDp21TrainingStatus(raw, 4, &status)
		== Dp21TrainingStatusCode::Ok);
	assert(IsDp21UhbrClockRecoveryComplete(status, 4));
	assert(IsDp21UhbrChannelEqualizationComplete(status, 4));
	Dp21TrainingStatus eqOnly = status;
	eqOnly.laneSymbolLocked[0] = false;
	assert(IsDp21UhbrChannelEqualizationComplete(eqOnly, 4));
	assert(IsDp21UhbrCdsComplete(status, 4));
	assert(status.requestedFfePreset[0] == 1);
	assert(status.requestedFfePreset[1] == 2);
	assert(status.requestedFfePreset[2] == 3);
	assert(status.requestedFfePreset[3] == 4);

	status.cdsInterlaneAlignDone = false;
	assert(!IsDp21UhbrCdsComplete(status, 4));
	status.eqInterlaneAlignDone = false;
	assert(IsDp21UhbrChannelEqualizationComplete(status, 4));
	assert(!IsDp21UhbrInterlaneAlignComplete(status));

	raw[2] |= 1 << 4;
	assert(DecodeDp21TrainingStatus(raw, 4, &status)
		== Dp21TrainingStatusCode::LinkTrainingFailed);
	assert(DecodeDp21TrainingStatus(raw, 3, &status)
		== Dp21TrainingStatusCode::InvalidArgument);

	assert(DecodeDp21TrainingAuxIntervalUs(0x00) == 2000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x01) == 4000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x80) == 1000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x82) == 3000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x7f) == 256000);
	assert(DecodeDp21TrainingAuxIntervalUs(0xff) == 128000);

	uint32_t channelEqDelay = 0;
	assert(DecodeDp21ChannelEqDelayUs(0x00, &channelEqDelay)
		&& channelEqDelay == 400);
	assert(DecodeDp21ChannelEqDelayUs(0x80, &channelEqDelay)
		&& channelEqDelay == 400);
	assert(DecodeDp21ChannelEqDelayUs(0x01, &channelEqDelay)
		&& channelEqDelay == 4000);
	assert(DecodeDp21ChannelEqDelayUs(0x02, &channelEqDelay)
		&& channelEqDelay == 8000);
	assert(DecodeDp21ChannelEqDelayUs(0x03, &channelEqDelay)
		&& channelEqDelay == 12000);
	assert(DecodeDp21ChannelEqDelayUs(0x04, &channelEqDelay)
		&& channelEqDelay == 16000);
	assert(DecodeDp21ChannelEqDelayUs(0x05, &channelEqDelay)
		&& channelEqDelay == 32000);
	assert(DecodeDp21ChannelEqDelayUs(0x06, &channelEqDelay)
		&& channelEqDelay == 64000);
	assert(!DecodeDp21ChannelEqDelayUs(0x07, &channelEqDelay));
	assert(!DecodeDp21ChannelEqDelayUs(0x00, nullptr));

	FakeTrainingOps ops;
	// TPS1: initial FFE request. First TPS2 poll needs one FFE update;
	// second poll reports lane EQ_DONE. Interlane align and CDS follow.
	for (uint8_t lanePair = 0; lanePair < 2; ++lanePair) {
		ops.fStatuses[0][lanePair] = 0x44;
		ops.fStatuses[1][lanePair] = 0x44;
		ops.fStatuses[2][lanePair] = 0x66;
	}
	ops.fStatuses[1][2] = 1 << 2;
	ops.fStatuses[2][2] = (1 << 2) | (1 << 3);
	assert(TrainDp21UhbrLink(ops, 4, 3)
		== Dp21UhbrTrainingResult::Success);
	assert(ops.fPatternCount == 4);
	assert(ops.fIntervalReads >= 2);
	assert(ops.fPatterns[0] == Dp21UhbrTrainingPattern::Tps1);
	assert(ops.fPatterns[1] == Dp21UhbrTrainingPattern::Tps2);
	assert(ops.fPatterns[2] == Dp21UhbrTrainingPattern::Tps2Cds);
	assert(ops.fPatterns[3] == Dp21UhbrTrainingPattern::Disabled);

	FakeTrainingOps failedOps;
	assert(TrainDp21UhbrLink(failedOps, 4, 2)
		== Dp21UhbrTrainingResult::ChannelEqualizationFailed);
	assert(failedOps.fPatterns[failedOps.fPatternCount - 1]
		== Dp21UhbrTrainingPattern::Disabled);
	assert(failedOps.fPatterns[failedOps.fPatternCount - 2]
		== Dp21UhbrTrainingPattern::Tps2);

	FakeTrainingOps auxFailedOps;
	auxFailedOps.fFailRead = true;
	assert(TrainDp21UhbrLink(auxFailedOps, 4, 2)
		== Dp21UhbrTrainingResult::AuxError);

	FakeTrainingOps unsupportedFfeOps;
	unsupportedFfeOps.fMaxFfePreset = 2;
	unsupportedFfeOps.fStatuses[0][4] = 0x03; // Lane 0 requests preset 3.
	assert(TrainDp21UhbrLink(unsupportedFfeOps, 4, 2)
		== Dp21UhbrTrainingResult::FfePresetUnsupported);
	assert(unsupportedFfeOps.fFfeWrites == 0);
	assert(unsupportedFfeOps.fPatterns[unsupportedFfeOps.fPatternCount - 1]
		== Dp21UhbrTrainingPattern::Disabled);

	FakeTrainingOps timeoutOps;
	timeoutOps.fAuxIntervalUs = 256000;
	assert(TrainDp21UhbrLink(timeoutOps, 4, 20)
		== Dp21UhbrTrainingResult::TrainingTimeout);
	assert(timeoutOps.fDelayTotal == 256000);
	assert(timeoutOps.fPatterns[timeoutOps.fPatternCount - 1]
		== Dp21UhbrTrainingPattern::Disabled);
	assert(TrainDp21UhbrLink(ops, 4, 21)
		== Dp21UhbrTrainingResult::InvalidArgument);

	assert(TrainDp21UhbrLink(ops, 3, 2)
		== Dp21UhbrTrainingResult::InvalidArgument);
	return 0;
}
