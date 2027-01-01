#include "dcn401_hpo_dp_backend.h"

#include <string.h>

namespace amdgpu_rdna4 {

Dcn401HpoDpPatternWriter::Dcn401HpoDpPatternWriter(
	Dcn401AuxRegisterIo& io, const Dcn401HpoDpPatternRegisterMap maps[4])
	:
	fIo(io)
{
	if (maps != nullptr)
		memcpy(fMaps, maps, sizeof(fMaps));
	else
		memset(fMaps, 0, sizeof(fMaps));
}


bool
Dcn401HpoDpPatternWriter::IsValid(uint8_t hpoEncoderInstance) const
{
	if (hpoEncoderInstance >= 4)
		return false;
	const Dcn401HpoDpPatternRegisterMap& map = fMaps[hpoEncoderInstance];
	if (map.baseIndex >= 16 || map.controlRegister == 0
		|| map.modeMask == 0 || map.modeShift >= 32
		|| (map.modeMask & ((uint32_t(1) << map.modeShift) - 1)) != 0) {
		return false;
	}
	const uint32_t maxMode = map.modeMask >> map.modeShift;
	if ((maxMode & (maxMode + 1)) != 0)
		return false;
	return map.modeLinkActive <= maxMode && map.modeTps1 <= maxMode
		&& map.modeTps2 <= maxMode;
}


bool
Dcn401HpoDpPatternWriter::SetPattern(uint8_t hpoEncoderInstance,
	Dp21UhbrTrainingPattern pattern)
{
	if (!IsValid(hpoEncoderInstance))
		return false;
	const Dcn401HpoDpPatternRegisterMap& map = fMaps[hpoEncoderInstance];

	uint8_t mode = map.modeLinkActive;
	switch (pattern) {
		case Dp21UhbrTrainingPattern::Disabled:
			mode = map.modeLinkActive;
			break;
		case Dp21UhbrTrainingPattern::Tps1:
			mode = map.modeTps1;
			break;
		case Dp21UhbrTrainingPattern::Tps2:
		case Dp21UhbrTrainingPattern::Tps2Cds:
			mode = map.modeTps2;
			break;
		default:
			return false;
	}

	if (!fIo.Lock())
		return false;
	uint32_t current = 0;
	const bool readOk = fIo.Read32(map.baseIndex, map.controlRegister,
		&current);
	if (!readOk) {
		fIo.Unlock();
		return false;
	}
	current = (current & ~map.modeMask)
		| ((uint32_t(mode) << map.modeShift) & map.modeMask);
	const bool writeOk = fIo.Write32(map.baseIndex, map.controlRegister,
		current);
	fIo.Unlock();
	return writeOk;
}


Dcn401HpoDpPhyBackendImpl::Dcn401HpoDpPhyBackendImpl(
	Dcn401HpoDpPatternWriter& patternWriter,
	Dcn401AtomBiosTransmitterControlExecutor& biosExecutor)
	:
	fPatternWriter(patternWriter),
	fBiosExecutor(biosExecutor)
{
}


bool
Dcn401HpoDpPhyBackendImpl::EnableHpoDpOutput(
	const Dcn401HpoDpPhyContext& context, const Dp21UhbrLinkConfig& config)
{
	if (config.laneCount != context.laneCount
		|| Dp21UhbrLinkRateToPixelClockKHz(config.rate)
			!= context.pixelClockKHz) {
		return false;
	}
	Dcn401AtomBiosTransmitterControlRequest request = {};
	if (!BuildDcn401AtomBiosOutputRequest(context,
			Dcn401AtomBiosTransmitterAction::EnableOutput, &request)) {
		return false;
	}
	return ExecuteTransmitterControl(request);
}


bool
Dcn401HpoDpPhyBackendImpl::DisableHpoDpOutput(
	const Dcn401HpoDpPhyContext& context)
{
	Dcn401AtomBiosTransmitterControlRequest request = {};
	if (!BuildDcn401AtomBiosOutputRequest(context,
			Dcn401AtomBiosTransmitterAction::DisableOutput, &request)) {
		return false;
	}
	return fBiosExecutor.Execute(request);
}


bool
Dcn401HpoDpPhyBackendImpl::SetHpoTrainingPattern(uint8_t hpoEncoderInstance,
	Dp21UhbrTrainingPattern pattern)
{
	return fPatternWriter.SetPattern(hpoEncoderInstance, pattern);
}


bool
Dcn401HpoDpPhyBackendImpl::IsFfePresetSupported(uint8_t preset) const
{
	return fBiosExecutor.IsFfePresetSupported(preset);
}


bool
Dcn401HpoDpPhyBackendImpl::ExecuteTransmitterControl(
	const Dcn401AtomBiosTransmitterControlRequest& request)
{
	if ((request.action != Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis
			&& request.action != Dcn401AtomBiosTransmitterAction::EnableOutput
			&& request.action != Dcn401AtomBiosTransmitterAction::DisableOutput)
		|| request.signal != Dcn401AtomBiosSignal::DisplayPortMst
		|| request.encoderObjectId == 0 || request.transmitterIndex >= 4
		|| request.hpdSource >= 4
		|| (request.laneCount != 1 && request.laneCount != 2
			&& request.laneCount != 4)
		|| request.pixelClockKHz == 0 || request.ffePreset > 0x0f) {
		return false;
	}
	return fBiosExecutor.Execute(request);
}

} // namespace amdgpu_rdna4
