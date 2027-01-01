#include "dcn401_hpo_dp_phy.h"

namespace amdgpu_rdna4 {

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
	return fBackend.SetHpoFfePreset(fContext, preset);
}

} // namespace amdgpu_rdna4
