#include "dp21_training_aux.h"

namespace amdgpu_rdna4 {

namespace {

static bool
EncodeTrainingPattern(Dp21UhbrTrainingPattern pattern, uint8_t* value)
{
	if (value == nullptr)
		return false;
	switch (pattern) {
		case Dp21UhbrTrainingPattern::Disabled:
			*value = 0;
			return true;
		case Dp21UhbrTrainingPattern::Tps1:
			*value = 1;
			return true;
		case Dp21UhbrTrainingPattern::Tps2:
			*value = 2;
			return true;
		case Dp21UhbrTrainingPattern::Tps2Cds:
			*value = 3;
			return true;
	}
	return false;
}

} // anonymous namespace


Dp21UhbrAuxTrainingOps::Dp21UhbrAuxTrainingOps(DpAuxChannel& aux,
	Dp21UhbrSourcePhyOps& source)
	:
	fAux(aux),
	fSource(source)
{
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::ConfigureLink(const Dp21UhbrLinkConfig& config)
{
	Dp21UhbrDpcdLinkConfig dpcdConfig = {};
	if (!BuildDp21UhbrDpcdLinkConfig(config, &dpcdConfig))
		return Dp21UhbrOperationStatus::PhyError;

	// Enable/configure the HPO source first, then commit the sink's DPCD
	// settings in the same order as AMD Display Core's link setup path.
	if (!fSource.ConfigureLink(config)) {
		(void)fSource.DisableLink();
		return Dp21UhbrOperationStatus::PhyError;
	}

	struct DpcdWrite {
		uint32_t address;
		uint8_t value;
	};
	const DpcdWrite writes[] = {
		{kDpDownspreadControlAddress, dpcdConfig.downspreadControl},
		{kDpLaneCountSetAddress, dpcdConfig.laneCountSet},
		{kDpLinkBandwidthSetAddress, dpcdConfig.linkBandwidthSet},
		{kDpMainLinkChannelCodingSetAddress, dpcdConfig.channelCodingSet}
	};
	for (uint8_t i = 0; i < sizeof(writes) / sizeof(writes[0]); ++i) {
		uint8_t value = writes[i].value;
		if (fAux.NativeWrite(writes[i].address, &value, 1) != DpAuxStatus::Ok) {
			(void)fSource.DisableLink();
			return Dp21UhbrOperationStatus::AuxError;
		}
	}
	return Dp21UhbrOperationStatus::Ok;
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::DisableLink()
{
	return fSource.DisableLink() ? Dp21UhbrOperationStatus::Ok
		: Dp21UhbrOperationStatus::PhyError;
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::SetPattern(Dp21UhbrTrainingPattern pattern)
{
	uint8_t dpcdValue = 0;
	if (!EncodeTrainingPattern(pattern, &dpcdValue))
		return Dp21UhbrOperationStatus::PhyError;

	// Match Display Core's order: program source symbols, then the sink's
	// DPCD pattern selector. Attempt the sink write even if source setup fails
	// so the caller's cleanup can leave both sides in a known disabled state.
	const bool sourceOk = fSource.SetTrainingPattern(pattern);
	if (fAux.NativeWrite(kDpTrainingPatternSetAddress, &dpcdValue, 1)
		!= DpAuxStatus::Ok) {
		return Dp21UhbrOperationStatus::AuxError;
	}
	return sourceOk ? Dp21UhbrOperationStatus::Ok
		: Dp21UhbrOperationStatus::PhyError;
}


bool
Dp21UhbrAuxTrainingOps::IsLaneFfePresetSupported(uint8_t lane,
	uint8_t preset) const
{
	return lane < kDp21LaneCountMax && preset <= 0x0f
		&& fSource.IsLaneFfePresetSupported(lane, preset);
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::SetLaneFfePresets(
	const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount)
{
	if (presets == nullptr
		|| (laneCount != 1 && laneCount != 2 && laneCount != 4)) {
		return Dp21UhbrOperationStatus::PhyError;
	}
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (!IsLaneFfePresetSupported(lane, presets[lane]))
			return Dp21UhbrOperationStatus::PhyError;
	}

	// HPO PHY implementations may support one link-wide preset rather than
	// independent lane presets. The source backend receives the whole vector
	// and must reject combinations it cannot represent.
	if (!fSource.SetLaneFfePresets(presets, laneCount))
		return Dp21UhbrOperationStatus::PhyError;
	if (fAux.NativeWrite(kDpTrainingLane0SetAddress, presets, laneCount)
		!= DpAuxStatus::Ok) {
		return Dp21UhbrOperationStatus::AuxError;
	}
	return Dp21UhbrOperationStatus::Ok;
}

Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::ReadLinkStatus(uint8_t status[kDp21LinkStatusSize])
{
	if (status == nullptr)
		return Dp21UhbrOperationStatus::AuxError;
	return fAux.NativeRead(kDpLinkStatusAddress, status,
		kDp21LinkStatusSize) == DpAuxStatus::Ok
		? Dp21UhbrOperationStatus::Ok : Dp21UhbrOperationStatus::AuxError;
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::ReadTrainingAuxIntervalUs(uint32_t* delayUs)
{
	if (delayUs == nullptr)
		return Dp21UhbrOperationStatus::AuxError;
	uint8_t dpcdValue = 0;
	if (fAux.NativeRead(kDpTrainingAuxReadIntervalAddress, &dpcdValue, 1)
		!= DpAuxStatus::Ok) {
		return Dp21UhbrOperationStatus::AuxError;
	}
	*delayUs = DecodeDp21TrainingAuxIntervalUs(dpcdValue);
	return *delayUs != 0 ? Dp21UhbrOperationStatus::Ok
		: Dp21UhbrOperationStatus::AuxError;
}


Dp21UhbrOperationStatus
Dp21UhbrAuxTrainingOps::WaitForIntraHopClear(uint32_t pollIntervalUs,
	uint32_t timeoutUs)
{
	if (pollIntervalUs == 0 || timeoutUs == 0)
		return Dp21UhbrOperationStatus::PhyError;

	uint32_t elapsedUs = 0;
	while (true) {
		uint8_t sinkStatus = 0;
		if (fAux.NativeRead(kDpSinkStatusAddress, &sinkStatus, 1)
			!= DpAuxStatus::Ok) {
			return Dp21UhbrOperationStatus::AuxError;
		}
		if ((sinkStatus & kDpIntraHopAuxReplyIndication) == 0)
			return Dp21UhbrOperationStatus::Ok;
		if (pollIntervalUs > timeoutUs - elapsedUs)
			return Dp21UhbrOperationStatus::Timeout;
		fAux.DelayMicroseconds(pollIntervalUs);
		elapsedUs += pollIntervalUs;
	}
}


void
Dp21UhbrAuxTrainingOps::DelayMicroseconds(uint32_t delay)
{
	fAux.DelayMicroseconds(delay);
}

} // namespace amdgpu_rdna4
