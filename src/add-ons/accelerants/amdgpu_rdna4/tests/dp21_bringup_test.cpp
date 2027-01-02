#include "../display/dp21/dp21_bringup.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeFecAux : public DpAuxBackend {
public:
	FakeFecAux()
		:
		fCapability(kDpFecCapable),
		fStatus(0),
		fSinkReady(false),
		fSourceEnabled(false),
		fAutoDetect(true),
		fReadCount(0)
	{
	}
	int32_t Transfer(DpAuxMessage& message)
	{
		if ((message.request & 0x0f) == kDpAuxNativeRead) {
			++fReadCount;
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				uint32_t address = message.address + (uint32_t)i;
				if (address == kDpFecCapabilityAddress)
					message.buffer[i] = fCapability;
				else if (address == kDpFecStatusAddress) {
					if (fAutoDetect && fSinkReady && fSourceEnabled)
						fStatus |= kDpFecDecodeEnabledDetected;
					if (fAutoDetect && !fSinkReady && !fSourceEnabled)
						fStatus |= kDpFecDecodeDisabledDetected;
					message.buffer[i] = fStatus;
				} else
					message.buffer[i] = 0;
			}
			return 0;
		}
		if ((message.request & 0x0f) == kDpAuxNativeWrite) {
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				uint32_t address = message.address + (uint32_t)i;
				if (address == kDpFecConfigurationAddress)
					fSinkReady = (message.buffer[i] & kDpFecReady) != 0;
				if (address == kDpFecStatusAddress)
					fStatus &= (uint8_t)~message.buffer[i];
			}
			return 0;
		}
		return -1;
	}
	void DelayMicroseconds(uint32_t) {}
	uint8_t fCapability;
	uint8_t fStatus;
	bool fSinkReady;
	bool fSourceEnabled;
	bool fAutoDetect;
	uint32_t fReadCount;
};

class FakeFecSource : public DpFecSourceOps {
public:
	explicit FakeFecSource(FakeFecAux& aux)
		: fAux(aux), fReady(false), fEnabled(false), fFailEnable(false),
		fDelayTotal(0) {}
	bool SetSourceFecReady(bool ready)
	{
		fReady = ready;
		return true;
	}
	bool SetSourceFecEnabled(bool enabled)
	{
		if (enabled && fFailEnable)
			return false;
		fEnabled = enabled;
		fAux.fSourceEnabled = enabled;
		return true;
	}
	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }
	FakeFecAux& fAux;
	bool fReady;
	bool fEnabled;
	bool fFailEnable;
	uint32_t fDelayTotal;
};

class FakeUhbrTrainingOps : public Dp21UhbrTrainingOps {
public:
	explicit FakeUhbrTrainingOps(FakeFecSource& source)
		: fSource(source), fStatusIndex(0), fReadCount(0),
		fPatternCount(0), fSawFecEnabledDuringTraining(false),
		fFailConfigure(false), fDisableCalls(0)
	{
		memset(fStatuses, 0, sizeof(fStatuses));
		memset(fPatterns, 0, sizeof(fPatterns));
	}
	Dp21UhbrOperationStatus ConfigureLink(const Dp21UhbrLinkConfig&)
	{
		return fFailConfigure ? Dp21UhbrOperationStatus::AuxError
			: Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus DisableLink()
	{
		++fDisableCalls;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus SetPattern(Dp21UhbrTrainingPattern pattern)
	{
		fPatterns[fPatternCount++] = pattern;
		return Dp21UhbrOperationStatus::Ok;
	}
	bool IsLaneFfePresetSupported(uint8_t, uint8_t preset) const
	{
		return preset <= 15;
	}
	Dp21UhbrOperationStatus SetLaneFfePresets(const uint8_t*, uint8_t)
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus ReadLinkStatus(
		uint8_t status[kDp21LinkStatusSize])
	{
		if (fSource.fEnabled)
			fSawFecEnabledDuringTraining = true;
		const uint8_t index = fStatusIndex < 3 ? fStatusIndex : 2;
		memcpy(status, fStatuses[index], kDp21LinkStatusSize);
		++fStatusIndex;
		++fReadCount;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus ReadTrainingAuxIntervalUs(uint32_t* delayUs)
	{
		if (delayUs == nullptr)
			return Dp21UhbrOperationStatus::AuxError;
		*delayUs = 1000;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus WaitForIntraHopClear(uint32_t, uint32_t)
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	void DelayMicroseconds(uint32_t) {}
	FakeFecSource& fSource;
	uint8_t fStatuses[3][kDp21LinkStatusSize];
	Dp21UhbrTrainingPattern fPatterns[8];
	uint8_t fStatusIndex;
	uint8_t fReadCount;
	uint8_t fPatternCount;
	bool fSawFecEnabledDuringTraining;
	bool fFailConfigure;
	uint32_t fDisableCalls;
};

static void
SetSuccessfulTraining(FakeUhbrTrainingOps& ops)
{
	for (uint8_t lanePair = 0; lanePair < 2; ++lanePair) {
		ops.fStatuses[0][lanePair] = 0x44;
		ops.fStatuses[1][lanePair] = 0x66;
		ops.fStatuses[2][lanePair] = 0x66;
	}
	ops.fStatuses[1][2] = 1 << 2;
	ops.fStatuses[2][2] = (1 << 2) | (1 << 3);
}

int
main()
{
	FakeFecAux auxBackend;
	DpAuxChannel aux(auxBackend);
	FakeFecSource source(auxBackend);
	DpFecController fec(aux, source);
	FakeUhbrTrainingOps training(source);
	SetSuccessfulTraining(training);
	Dp21UhbrLinkConfig linkConfig = {
		Dp21UhbrLinkRate::Uhbr10, 4, true, false
	};

	Dp21UhbrBringupReport report = BringUpDp21UhbrLink(fec, training,
		linkConfig, 3);
	assert(report.stage == Dp21UhbrBringupStage::Complete);
	assert(report.linkConfigStatus == Dp21UhbrOperationStatus::Ok);
	assert(report.linkDisableStatus == Dp21UhbrOperationStatus::Ok);
	assert(report.fecResult == DpFecResult::Ok);
	assert(report.trainingResult == Dp21UhbrTrainingResult::Success);
	assert(fec.State() == DpFecState::Enabled);
	assert(source.fReady && source.fEnabled);
	assert(!training.fSawFecEnabledDuringTraining);
	assert(source.fDelayTotal >= 7);

	FakeFecAux configFailBackend;
	DpAuxChannel configFailAux(configFailBackend);
	FakeFecSource configFailSource(configFailBackend);
	DpFecController configFailFec(configFailAux, configFailSource);
	FakeUhbrTrainingOps configFailTraining(configFailSource);
	configFailTraining.fFailConfigure = true;
	report = BringUpDp21UhbrLink(configFailFec, configFailTraining,
		linkConfig, 3);
	assert(report.stage == Dp21UhbrBringupStage::LinkConfig);
	assert(report.linkConfigStatus == Dp21UhbrOperationStatus::AuxError);
	assert(report.trainingResult == Dp21UhbrTrainingResult::AuxError);
	assert(configFailTraining.fDisableCalls == 1);
	assert(configFailTraining.fReadCount == 0);

	FakeFecAux noFecBackend;
	noFecBackend.fCapability = 0;
	DpAuxChannel noFecAux(noFecBackend);
	FakeFecSource noFecSource(noFecBackend);
	DpFecController noFec(noFecAux, noFecSource);
	FakeUhbrTrainingOps skippedTraining(noFecSource);
	report = BringUpDp21UhbrLink(noFec, skippedTraining, linkConfig, 3);
	assert(report.stage == Dp21UhbrBringupStage::FecPrepare);
	assert(skippedTraining.fDisableCalls == 1);
	assert(report.fecResult == DpFecResult::NotSupported);
	assert(skippedTraining.fReadCount == 0);

	FakeFecAux trainingFailBackend;
	DpAuxChannel trainingFailAux(trainingFailBackend);
	FakeFecSource trainingFailSource(trainingFailBackend);
	DpFecController trainingFailFec(trainingFailAux, trainingFailSource);
	FakeUhbrTrainingOps failedTraining(trainingFailSource);
	report = BringUpDp21UhbrLink(trainingFailFec, failedTraining,
		linkConfig, 2);
	assert(report.stage == Dp21UhbrBringupStage::LinkTraining);
	assert(failedTraining.fDisableCalls == 1);
	assert(report.trainingResult
		== Dp21UhbrTrainingResult::ChannelEqualizationFailed);
	assert(trainingFailFec.State() == DpFecState::NotReady);
	assert(!trainingFailBackend.fSinkReady && !trainingFailSource.fReady);

	FakeFecAux enableFailBackend;
	DpAuxChannel enableFailAux(enableFailBackend);
	FakeFecSource enableFailSource(enableFailBackend);
	enableFailSource.fFailEnable = true;
	DpFecController enableFailFec(enableFailAux, enableFailSource);
	FakeUhbrTrainingOps enableFailTraining(enableFailSource);
	SetSuccessfulTraining(enableFailTraining);
	report = BringUpDp21UhbrLink(enableFailFec, enableFailTraining,
		linkConfig, 3);
	assert(report.stage == Dp21UhbrBringupStage::FecEnable);
	assert(enableFailTraining.fDisableCalls == 1);
	assert(report.fecResult == DpFecResult::SourceError);
	assert(enableFailFec.State() == DpFecState::NotReady);
	assert(!enableFailBackend.fSinkReady && !enableFailSource.fReady);
	return 0;
}
