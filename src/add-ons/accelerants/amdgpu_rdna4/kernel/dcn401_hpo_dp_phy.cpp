#include "dcn401_hpo_dp_phy.h"

namespace amdgpu_rdna4 {

bool
BuildDcn401HpoDpPhyContext(const Dcn401ConnectorRoute& route,
	uint8_t hpoEncoderInstance, uint8_t hpoEngineId,
	const Dp21UhbrLinkConfig& config, Dcn401HpoDpPhyContext* context)
{
	Dp21UhbrDpcdLinkConfig dpcdConfig = {};
	if (context == nullptr || route.connectorObjectId == 0
		|| route.encoderObjectId == 0 || route.transmitterIndex >= 4
		|| route.auxChannel == 0 || route.auxChannel > 4
		|| route.hpdSource >= 4 || hpoEncoderInstance >= kDcn401HpoDpEngineCount
		|| hpoEngineId != kDcn401HpoDpEngineIdBase + hpoEncoderInstance
		|| !BuildDp21UhbrDpcdLinkConfig(config, &dpcdConfig)) {
		return false;
	}

	Dcn401HpoDpPhyContext decoded = {};
	decoded.hpoEncoderInstance = hpoEncoderInstance;
	decoded.hpoEngineId = hpoEngineId;
	decoded.connectorObjectId = route.connectorObjectId;
	decoded.encoderObjectId = route.encoderObjectId;
	decoded.transmitterIndex = route.transmitterIndex;
	decoded.hpdSource = route.hpdSource;
	decoded.laneCount = config.laneCount;
	decoded.pixelClockKHz = dpcdConfig.pixelClockKHz;
	*context = decoded;
	return true;
}


bool
BuildDcn401AtomBiosTransmitterControlRequest(
	const Dcn401HpoDpPhyContext& context, uint8_t preset,
	Dcn401AtomBiosTransmitterControlRequest* request)
{
	if (request == nullptr || context.hpoEncoderInstance >= kDcn401HpoDpEngineCount
		|| context.hpoEngineId != kDcn401HpoDpEngineIdBase
			+ context.hpoEncoderInstance
		|| context.connectorObjectId == 0 || context.encoderObjectId == 0
		|| context.transmitterIndex >= 4
		|| context.hpdSource >= 4
		|| (context.laneCount != 1 && context.laneCount != 2
			&& context.laneCount != 4)
		|| context.pixelClockKHz == 0 || preset > 0x0f) {
		return false;
	}
	Dcn401AtomBiosTransmitterControlRequest decoded = {};
	decoded.action =
		Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis;
	decoded.signal = Dcn401AtomBiosSignal::DisplayPortMst;
	decoded.connectorObjectId = context.connectorObjectId;
	decoded.encoderObjectId = context.encoderObjectId;
	decoded.transmitterIndex = context.transmitterIndex;
	decoded.hpdSource = context.hpdSource;
	decoded.hpoEngineId = context.hpoEngineId;
	decoded.laneCount = context.laneCount;
	decoded.pixelClockKHz = context.pixelClockKHz;
	decoded.ffePreset = preset;
	*request = decoded;
	return true;
}


bool
BuildDcn401AtomBiosOutputRequest(const Dcn401HpoDpPhyContext& context,
	Dcn401AtomBiosTransmitterAction action,
	Dcn401AtomBiosTransmitterControlRequest* request)
{
	if (request == nullptr
		|| (action != Dcn401AtomBiosTransmitterAction::EnableOutput
			&& action != Dcn401AtomBiosTransmitterAction::DisableOutput)
		|| context.hpoEncoderInstance >= kDcn401HpoDpEngineCount
		|| context.hpoEngineId != kDcn401HpoDpEngineIdBase
			+ context.hpoEncoderInstance
		|| context.connectorObjectId == 0 || context.encoderObjectId == 0
		|| context.transmitterIndex >= 4 || context.hpdSource >= 4
		|| (context.laneCount != 1 && context.laneCount != 2
			&& context.laneCount != 4)
		|| context.pixelClockKHz == 0) {
		return false;
	}
	Dcn401AtomBiosTransmitterControlRequest decoded = {};
	decoded.action = action;
	decoded.signal = Dcn401AtomBiosSignal::DisplayPortMst;
	decoded.connectorObjectId = context.connectorObjectId;
	decoded.encoderObjectId = context.encoderObjectId;
	decoded.transmitterIndex = context.transmitterIndex;
	decoded.hpdSource = context.hpdSource;
	decoded.hpoEngineId = context.hpoEngineId;
	decoded.laneCount = context.laneCount;
	decoded.pixelClockKHz = context.pixelClockKHz;
	decoded.ffePreset = 0;
	*request = decoded;
	return true;
}


Dcn401HpoDpSourcePhyOps::Dcn401HpoDpSourcePhyOps(
	Dcn401HpoDpPhyBackend& backend, const Dcn401HpoDpPhyContext& context)
	:
	fBackend(backend),
	fContext(context)
{
}


bool
Dcn401HpoDpSourcePhyOps::IsValid() const
{
	return fContext.hpoEncoderInstance < kDcn401HpoDpEngineCount
		&& fContext.hpoEngineId == kDcn401HpoDpEngineIdBase
			+ fContext.hpoEncoderInstance
		&& fContext.connectorObjectId != 0
		&& fContext.encoderObjectId != 0
		&& fContext.transmitterIndex < 4
		&& fContext.hpdSource < 4
		&& (fContext.laneCount == 1 || fContext.laneCount == 2
			|| fContext.laneCount == 4)
		&& fContext.pixelClockKHz != 0;
}


bool
Dcn401HpoDpSourcePhyOps::ConfigureLink(const Dp21UhbrLinkConfig& config)
{
	if (!IsValid() || config.laneCount != fContext.laneCount
		|| Dp21UhbrLinkRateToPixelClockKHz(config.rate)
			!= fContext.pixelClockKHz) {
		return false;
	}
	return fBackend.EnableHpoDpOutput(fContext, config);
}


bool
Dcn401HpoDpSourcePhyOps::DisableLink()
{
	return IsValid() && fBackend.DisableHpoDpOutput(fContext);
}


bool
Dcn401HpoDpSourcePhyOps::SetTrainingPattern(
	Dp21UhbrTrainingPattern pattern)
{
	if (!IsValid())
		return false;

	// DCN31/32 HPO exposes TPS1 and TPS2 physical modes. The sink receives
	// DPCD TPS2_CDS while the source continues to emit TPS2 during CDS.
	if (pattern == Dp21UhbrTrainingPattern::Tps2Cds)
		pattern = Dp21UhbrTrainingPattern::Tps2;
	return fBackend.SetHpoTrainingPattern(fContext.hpoEncoderInstance,
		pattern);
}


bool
Dcn401HpoDpSourcePhyOps::IsLaneFfePresetSupported(uint8_t lane,
	uint8_t preset) const
{
	return IsValid() && lane < fContext.laneCount && preset <= 0x0f
		&& fBackend.IsFfePresetSupported(preset);
}


bool
Dcn401HpoDpSourcePhyOps::SetLaneFfePresets(
	const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount)
{
	if (!IsValid() || presets == nullptr || laneCount != fContext.laneCount)
		return false;

	// DCN401 HPO's set_ffe operation sends one VBIOS transmitter-control
	// preset for the entire link. Refuse unequal lane requests.
	const uint8_t preset = presets[0];
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (presets[lane] != preset
			|| !IsLaneFfePresetSupported(lane, presets[lane])) {
			return false;
		}
	}
	Dcn401AtomBiosTransmitterControlRequest request = {};
	if (!BuildDcn401AtomBiosTransmitterControlRequest(fContext, preset,
			&request)) {
		return false;
	}
	return fBackend.ExecuteTransmitterControl(request);
}

} // namespace amdgpu_rdna4
