#include "dcn401_hpo_dp_phy.h"

namespace amdgpu_rdna4 {

bool
BuildDcn401HpoDpPhyContext(const Dcn401ConnectorRoute& route,
	uint8_t hpoEncoderInstance, uint8_t hpoEngineId, uint8_t laneCount,
	uint32_t pixelClockKHz, Dcn401HpoDpPhyContext* context)
{
	if (context == nullptr || route.connectorObjectId == 0
		|| route.encoderObjectId == 0 || route.transmitterIndex >= 4
		|| route.auxChannel == 0 || route.auxChannel > 4
		|| route.hpdSource >= 4 || hpoEncoderInstance >= 4
		|| (laneCount != 1 && laneCount != 2 && laneCount != 4)
		|| pixelClockKHz == 0) {
		return false;
	}

	Dcn401HpoDpPhyContext decoded = {};
	decoded.hpoEncoderInstance = hpoEncoderInstance;
	decoded.hpoEngineId = hpoEngineId;
	decoded.encoderObjectId = route.encoderObjectId;
	decoded.transmitterIndex = route.transmitterIndex;
	decoded.hpdSource = route.hpdSource;
	decoded.laneCount = laneCount;
	decoded.pixelClockKHz = pixelClockKHz;
	*context = decoded;
	return true;
}


bool
BuildDcn401AtomBiosTransmitterControlRequest(const Dcn401HpoDpPhyContext& context,
	uint8_t preset, Dcn401AtomBiosTransmitterControlRequest* request)
{
	if (request == nullptr || context.hpoEncoderInstance >= 4
		|| context.encoderObjectId == 0 || context.transmitterIndex >= 4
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
	return fContext.hpoEncoderInstance < 4
		&& fContext.encoderObjectId != 0
		&& fContext.transmitterIndex < 4
		&& fContext.hpdSource < 4
		&& (fContext.laneCount == 1 || fContext.laneCount == 2
			|| fContext.laneCount == 4)
		&& fContext.pixelClockKHz != 0;
}


bool
Dcn401HpoDpSourcePhyOps::SetTrainingPattern(
	Dp21UhbrTrainingPattern pattern)
{
	if (!IsValid())
		return false;

	// The DCN31/32 HPO DP encoder exposes TPS1 and TPS2 training modes.
	// The sink uses DPCD pattern 3 for TPS2_CDS; the source continues to emit
	// the TPS2 physical training pattern during CDS.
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
	// preset for the entire link. AMD's reference training policy sets
	// disallow_per_lane_settings=true. Refuse unequal lane requests rather
	// than silently applying lane 0's value to every transmitter lane.
	const uint8_t preset = presets[0];
	for (uint8_t lane = 0; lane < laneCount; ++lane) {
		if (presets[lane] != preset
			|| !IsLaneFfePresetSupported(lane, presets[lane])) {
			return false;
		}
	}
	Dcn401AtomBiosTransmitterControlRequest request = {};
	if (!BuildDcn401AtomBiosTransmitterControlRequest(fContext, preset, &request))
		return false;
	return fBackend.ExecuteTransmitterControl(request);
}

} // namespace amdgpu_rdna4
