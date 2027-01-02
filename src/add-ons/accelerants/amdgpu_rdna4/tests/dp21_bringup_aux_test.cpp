#include "../display/dp21/dp21_bringup.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeBringupAux : public DpAuxBackend {
public:
	FakeBringupAux()
		:
		channelCoding(kDpCapAnsi128b132b),
		uhbrRates(Uhbr10),
		trainingInterval(0x80),
		cableAttributes(0x08),
		lttprCount(0),
		fecCapability(kDpFecCapable),
		sinkFecReady(false),
		sourceFecReady(false),
		sourceFecEnabled(false),
		readCount(0)
	{
	}
	int32_t Transfer(DpAuxMessage& message)
	{
		if (message.buffer == nullptr)
			return -1;
		if ((message.request & 0x0f) == kDpAuxNativeRead) {
			++readCount;
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				const uint32_t address = message.address + (uint32_t)i;
				uint8_t value = 0;
				if (address == kDpcdMainLinkChannelCoding)
					value = channelCoding;
				else if (address == kDpcdUhbrSupportedRates)
					value = uhbrRates;
				else if (address == kDpcdUhbrTrainingAuxInterval)
					value = trainingInterval;
				else if (address == kDpcdCableAttributesUpdatedByDprx)
					value = cableAttributes;
				else if (address == kDpcdPhyRepeaterCount)
					value = lttprCount;
				else if (address == kDpFecCapabilityAddress)
					value = fecCapability;
				else if (address == kDpFecStatusAddress) {
					if (sinkFecReady && sourceFecEnabled)
						value = kDpFecDecodeEnabledDetected;
					else if (!sinkFecReady && !sourceFecReady
						&& !sourceFecEnabled) {
						value = kDpFecDecodeDisabledDetected;
					}
				}
				message.buffer[i] = value;
			}
			return 0;
		}
		if ((message.request & 0x0f) == kDpAuxNativeWrite) {
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				const uint32_t address = message.address + (uint32_t)i;
				if (address == kDpFecConfigurationAddress) {
					sinkFecReady = (message.buffer[i] & kDpFecReady) != 0;
				}
			}
			return 0;
		}
		return -1;
	}
	void DelayMicroseconds(uint32_t) {}

	uint8_t channelCoding;
	uint8_t uhbrRates;
	uint8_t trainingInterval;
	uint8_t cableAttributes;
	uint8_t lttprCount;
	uint8_t fecCapability;
	bool sinkFecReady;
	bool sourceFecReady;
	bool sourceFecEnabled;
	uint32_t readCount;
};

class FakeBringupFecSource : public DpFecSourceOps {
public:
	explicit FakeBringupFecSource(FakeBringupAux& aux) : fAux(aux) {}
	bool SetSourceFecReady(bool ready)
	{
		fAux.sourceFecReady = ready;
		return true;
	}
	bool SetSourceFecEnabled(bool enabled)
	{
		fAux.sourceFecEnabled = enabled;
		return true;
	}
	void DelayMicroseconds(uint32_t) {}
	FakeBringupAux& fAux;
};

class FakeBringupTraining : public Dp21UhbrTrainingOps {
public:
	FakeBringupTraining()
		:
		configureCount(0),
		disableCount(0),
		patternCount(0),
		fLastConfig{Dp21UhbrLinkRate::Uhbr10, 1, false, false}
	{
	}
	Dp21UhbrOperationStatus ConfigureLink(const Dp21UhbrLinkConfig& config)
	{
		fLastConfig = config;
		++configureCount;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus DisableLink()
	{
		++disableCount;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus SetPattern(Dp21UhbrTrainingPattern)
	{
		++patternCount;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus ReadLinkStatus(
		uint8_t status[kDp21LinkStatusSize])
	{
		if (status == nullptr)
			return Dp21UhbrOperationStatus::PhyError;
		memset(status, 0, kDp21LinkStatusSize);
		status[0] = 0xff;
		status[1] = 0xff;
		status[2] = 0x0c;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus ReadTrainingAuxIntervalUs(uint32_t* delayUs)
	{
		if (delayUs == nullptr)
			return Dp21UhbrOperationStatus::PhyError;
		*delayUs = 1000;
		return Dp21UhbrOperationStatus::Ok;
	}
	Dp21UhbrOperationStatus WaitForIntraHopClear(uint32_t,
		uint32_t)
	{
		return Dp21UhbrOperationStatus::Ok;
	}
	void DelayMicroseconds(uint32_t) {}

	bool IsLaneFfePresetSupported(uint8_t, uint8_t preset) const
	{
		return preset <= 3;
	}
	Dp21UhbrOperationStatus SetLaneFfePresets(
		const uint8_t[kDp21LaneCountMax], uint8_t)
	{
		return Dp21UhbrOperationStatus::Ok;
	}

	uint32_t configureCount;
	uint32_t disableCount;
	uint32_t patternCount;
	Dp21UhbrLinkConfig fLastConfig;
};

static Dp21UhbrBringupReport
RunBringup(FakeBringupAux& backend, FakeBringupTraining& training,
	uint64_t requiredPayloadBps)
{
	DpAuxChannel aux(backend);
	FakeBringupFecSource fecSource(backend);
	DpFecController fec(aux, fecSource);
	return BringUpDp21UhbrLinkFromAux(aux, Uhbr10, 4, 4,
		requiredPayloadBps, true, false, fec, training, 2, 4, 1);
}

int
main()
{
	FakeBringupAux backend;
	FakeBringupTraining training;
	Dp21UhbrBringupReport report = RunBringup(backend, training,
		1000000000ULL);
	fprintf(stderr, "bringup stage=%u training=%u fec=%u capability=%u link=%u cleanup=%u disable=%u\\n",
		(unsigned)report.stage, (unsigned)report.trainingResult,
		(unsigned)report.fecResult, (unsigned)report.capabilityStatus,
		(unsigned)report.linkSelectionStatus, (unsigned)report.cleanupResult,
		(unsigned)report.linkDisableStatus);
	assert(report.stage == Dp21UhbrBringupStage::Complete);
	assert(report.capabilityStatus == Dp21CapabilityReadStatus::Ok);
	assert(report.linkSelectionStatus == Dp21LinkStatus::Ok);
	assert(report.trainingResult == Dp21UhbrTrainingResult::Success);
	assert(training.configureCount == 1);
	assert(training.fLastConfig.rate == Dp21UhbrLinkRate::Uhbr10);
	assert(training.fLastConfig.laneCount == 1);
	assert(backend.sinkFecReady && backend.sourceFecEnabled);

	FakeBringupAux noCoding;
	noCoding.channelCoding = 0x01;
	FakeBringupTraining skipped;
	report = RunBringup(noCoding, skipped, 1000000000ULL);
	assert(report.stage == Dp21UhbrBringupStage::CapabilityRead);
	assert(report.trainingResult
		== Dp21UhbrTrainingResult::CapabilityUnsupported);
	assert(skipped.configureCount == 0);

	FakeBringupAux repeater;
	repeater.lttprCount = 1;
	FakeBringupTraining noRepeaterTraining;
	report = RunBringup(repeater, noRepeaterTraining, 1000000000ULL);
	assert(report.stage == Dp21UhbrBringupStage::CapabilityRead);
	assert(report.capabilityStatus
		== Dp21CapabilityReadStatus::UnsupportedTopology);
	assert(noRepeaterTraining.configureCount == 0);

	FakeBringupAux insufficient;
	FakeBringupTraining noBandwidthTraining;
	report = RunBringup(insufficient, noBandwidthTraining,
		100000000000ULL);
	assert(report.stage == Dp21UhbrBringupStage::LinkSelection);
	assert(report.trainingResult
		== Dp21UhbrTrainingResult::LinkSelectionFailed);
	assert(noBandwidthTraining.configureCount == 0);

	return 0;
}
