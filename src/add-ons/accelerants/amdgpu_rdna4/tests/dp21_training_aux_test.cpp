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
		fFailFfe(false), fPatternCount(0), fFfeWrites(0)
	{
		memset(fPatterns, 0, sizeof(fPatterns));
		memset(fPresets, 0, sizeof(fPresets));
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
	bool SetLaneFfePreset(uint8_t lane, uint8_t preset)
	{
		if (lane >= kDp21LaneCountMax)
			return false;
		fPresets[lane] = preset;
		++fFfeWrites;
		return !fFailFfe;
	}

	uint8_t fMaxPreset;
	bool fFailPattern;
	bool fFailFfe;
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
	assert(ops.SetLaneFfePreset(2, 9) == Dp21UhbrOperationStatus::Ok);
	assert(backend.dpcd[kDpTrainingLane0SetAddress + 2] == 9);
	assert(source.fPresets[2] == 9);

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
