#include "../display/dp21/dp21_training_aux.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeTrainingAuxBackend : public DpAuxBackend {
public:
	FakeTrainingAuxBackend() : fFailRead(false), fFailWrite(false),
		fDelayTotal(0), fWriteCount(0)
	{
		memset(dpcd, 0, sizeof(dpcd));
	}
	int32_t Transfer(DpAuxMessage& message)
	{
		if (message.address + message.size > sizeof(dpcd))
			return -1;
		if (message.request == kDpAuxNativeRead) {
			if (fFailRead)
				return -1;
			memcpy(message.buffer, dpcd + message.address, message.size);
		} else if (message.request == kDpAuxNativeWrite) {
			if (fFailWrite)
				return -1;
			memcpy(dpcd + message.address, message.buffer, message.size);
			++fWriteCount;
		} else {
			return -1;
		}
		message.reply = kDpAuxNativeReplyAck;
		message.transferred = message.size;
		return 0;
	}
	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }

	uint8_t dpcd[0x10000];
	bool fFailRead;
	bool fFailWrite;
	uint32_t fDelayTotal;
	uint32_t fWriteCount;
};

class FakeTrainingSource : public Dp21UhbrSourcePhyOps {
public:
	FakeTrainingSource() : fMaxPreset(12), fFailPattern(false),
		fFailFfe(false), fFailConfigure(false), fFailDisable(false),
		fConfigureCalls(0), fDisableCalls(0), fPatternCount(0), fFfeWrites(0)
	{
		memset(fPatterns, 0, sizeof(fPatterns));
		memset(fPresets, 0, sizeof(fPresets));
	}
	bool ConfigureLink(const Dp21UhbrLinkConfig& config)
	{
		fLastConfig = config;
		++fConfigureCalls;
		return !fFailConfigure;
	}
	bool DisableLink()
	{
		++fDisableCalls;
		return !fFailDisable;
	}
	bool SetTrainingPattern(Dp21UhbrTrainingPattern pattern)
	{
		if (fPatternCount < 8)
			fPatterns[fPatternCount++] = pattern;
		return !fFailPattern;
	}
	bool IsLaneFfePresetSupported(uint8_t lane, uint8_t preset) const
	{
		return lane < kDp21LaneCountMax && preset <= fMaxPreset;
	}
	bool SetLaneFfePresets(const uint8_t presets[kDp21LaneCountMax],
		uint8_t laneCount)
	{
		if (laneCount != 1 && laneCount != 2 && laneCount != 4)
			return false;
		memcpy(fPresets, presets, laneCount);
		++fFfeWrites;
		return !fFailFfe;
	}

	uint8_t fMaxPreset;
	bool fFailPattern;
	bool fFailFfe;
	bool fFailConfigure;
	bool fFailDisable;
	uint32_t fConfigureCalls;
	uint32_t fDisableCalls;
	Dp21UhbrLinkConfig fLastConfig;
	Dp21UhbrTrainingPattern fPatterns[8];
	uint8_t fPresets[kDp21LaneCountMax];
	uint8_t fPatternCount;
	uint32_t fFfeWrites;
};

int
main()
{
	FakeTrainingAuxBackend backend;
	DpAuxChannel aux(backend);
	FakeTrainingSource source;
	Dp21UhbrAuxTrainingOps ops(aux, source);

	Dp21UhbrLinkConfig linkConfig = {
		Dp21UhbrLinkRate::Uhbr13_5, 4, true, false
	};
	assert(ops.ConfigureLink(linkConfig) == Dp21UhbrOperationStatus::Ok);
	assert(source.fConfigureCalls == 1);
	const uint32_t writesBeforeSourceFail = backend.fWriteCount;
	source.fFailConfigure = true;
	assert(ops.ConfigureLink(linkConfig) == Dp21UhbrOperationStatus::PhyError);
	assert(source.fDisableCalls == 1);
	assert(backend.fWriteCount == writesBeforeSourceFail);
	source.fFailConfigure = false;

	assert(source.fLastConfig.rate == Dp21UhbrLinkRate::Uhbr13_5);
	assert(backend.dpcd[kDpDownspreadControlAddress] == 0);
	assert(backend.dpcd[kDpLaneCountSetAddress] == 0x84);
	assert(backend.dpcd[kDpLinkBandwidthSetAddress] == 0x04);
	assert(backend.dpcd[kDpMainLinkChannelCodingSetAddress] == 0x02);
	backend.fFailWrite = true;
	assert(ops.ConfigureLink(linkConfig) == Dp21UhbrOperationStatus::AuxError);
	assert(source.fDisableCalls == 2);
	backend.fFailWrite = false;
	assert(ops.DisableLink() == Dp21UhbrOperationStatus::Ok);
	assert(source.fDisableCalls == 3);

	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Tps1)
		== Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingPatternSetAddress] == 1);
	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Tps2)
		== Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingPatternSetAddress] == 2);
	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Tps2Cds)
		== Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingPatternSetAddress] == 3);
	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Disabled)
		== Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingPatternSetAddress] == 0);

	assert(ops.IsLaneFfePresetSupported(1, 12));
	assert(!ops.IsLaneFfePresetSupported(1, 13));
	const uint8_t requestedPresets[kDp21LaneCountMax] = {7, 9, 12, 5};
	assert(ops.SetLaneFfePresets(requestedPresets, 4)
		== Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingLane0SetAddress] == 7);
	assert(backend.dpcd[kDpTrainingLane0SetAddress + 1] == 9);
	assert(backend.dpcd[kDpTrainingLane0SetAddress + 2] == 12);
	assert(backend.dpcd[kDpTrainingLane0SetAddress + 3] == 5);
	assert(source.fPresets[0] == 7 && source.fPresets[1] == 9
		&& source.fPresets[2] == 12);
	const uint32_t writesBeforePhyFailure = backend.fWriteCount;
	source.fFailFfe = true;
	assert(ops.SetLaneFfePresets(requestedPresets, 4)
		== Dp21UhbrOperationStatus::PhyError);
	assert(backend.fWriteCount == writesBeforePhyFailure);
	source.fFailFfe = false;


	for (uint8_t i = 0; i < kDp21LinkStatusSize; ++i)
		backend.dpcd[kDpLinkStatusAddress + i] = i + 1;
	uint8_t status[kDp21LinkStatusSize] = {};
	assert(ops.ReadLinkStatus(status) == Dp21UhbrOperationStatus::Ok);
	for (uint8_t i = 0; i < kDp21LinkStatusSize; ++i)
		assert(status[i] == i + 1);

	backend.dpcd[kDpTrainingAuxReadIntervalAddress] = 0x80;
	uint32_t delayUs = 0;
	assert(ops.ReadTrainingAuxIntervalUs(&delayUs)
		== Dp21UhbrOperationStatus::Ok);
	assert(delayUs == 1000);
	ops.DelayMicroseconds(250);
	assert(backend.fDelayTotal == 250);

	backend.fFailWrite = true;
	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Tps1)
		== Dp21UhbrOperationStatus::AuxError);
	backend.fFailWrite = false;
	assert(ops.WaitForIntraHopClear(500, 500000)
		== Dp21UhbrOperationStatus::Ok);
	backend.dpcd[kDpSinkStatusAddress] = kDpIntraHopAuxReplyIndication;
	assert(ops.WaitForIntraHopClear(10, 20)
		== Dp21UhbrOperationStatus::Timeout);
	assert(backend.fDelayTotal == 270);

	backend.fFailRead = true;
	assert(ops.ReadLinkStatus(status) == Dp21UhbrOperationStatus::AuxError);
	assert(ops.ReadTrainingAuxIntervalUs(&delayUs)
		== Dp21UhbrOperationStatus::AuxError);

	source.fFailPattern = true;
	assert(ops.SetPattern(Dp21UhbrTrainingPattern::Tps1)
		== Dp21UhbrOperationStatus::PhyError);

	return 0;
}
