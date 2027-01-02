#include "dcn401_hpo_dp_backend.h"

#include <string.h>

namespace amdgpu_rdna4 {


bool
Dcn401Navi48HpoDpPatternRegisterMaps(Dcn401HpoDpPatternRegisterMap maps[4])
{
	if (maps == nullptr)
		return false;

	// DCN 4.1.0 generated offsets, commit
	// b82f0759346617b2cb84d8cc2d4a179795d4efd0:
	// DP_DPHY_SYM320..323_DP_DPHY_SYM32_CONTROL.
	const uint32_t controlRegisters[4] = {
		0x36b4, 0x3788, 0x385c, 0x3930
	};
	for (uint8_t i = 0; i < 4; ++i) {
		Dcn401HpoDpPatternRegisterMap map = {};
		map.baseIndex = 2;
		map.controlRegister = controlRegisters[i];
		map.modeMask = 0x00000030;
		map.modeShift = 4;
		// enum dp2_link_mode in Linux Display Core:
		// TPS1=0, TPS2=1, ACTIVE=2, TEST_PATTERN=3.
		map.modeTps1 = 0;
		map.modeTps2 = 1;
		map.modeLinkActive = 2;
		maps[i] = map;
	}
	return true;
}


bool
Dcn401Navi48HpoDpControlRegisterMaps(
	Dcn401HpoDpControlRegisterMap maps[4])
{
	if (maps == nullptr)
		return false;

	// DCN 4.1.0 generated register offsets. The DCN401 resource pool
	// uses the DCN31 HPO encoder implementation with DCN401 offsets.
	const uint32_t clockRegisters[4] = {
		0x369f, 0x3773, 0x3847, 0x391b
	};
	const uint32_t controlRegisters[4] = {
		0x36b4, 0x3788, 0x385c, 0x3930
	};
	const uint32_t statusRegisters[4] = {
		0x36b5, 0x3789, 0x385d, 0x3931
	};
	for (uint8_t i = 0; i < 4; ++i) {
		Dcn401HpoDpControlRegisterMap map = {};
		map.baseIndex = 2;
		map.clockControlRegister = clockRegisters[i];
		map.clockEnableMask = 0x00000001;
		map.controlRegister = controlRegisters[i];
		map.statusRegister = statusRegisters[i];
		map.statusMask = 0x00000001;
		map.dphyResetMask = 0x00000002;
		map.dphyEnableMask = 0x00000001;
		map.precoderEnableMask = 0x00000004;
		map.laneCountMask = 0x00000300;
		map.laneCountShift = 8;
		maps[i] = map;
	}
	return true;
}



bool
BuildDcn401AtomBiosV17TransmitterControlPayload(
	const Dcn401AtomBiosTransmitterControlRequest& request,
	Dcn401AtomBiosTransmitterControlV17Payload* payload)
{
	if (payload == nullptr
		|| request.signal != Dcn401AtomBiosSignal::DisplayPortMst
		|| request.connectorObjectId == 0
		|| (request.connectorObjectId & 0x00ff) == 0
		|| request.encoderObjectId == 0 || request.transmitterIndex >= 4
		|| request.hpdSource >= 4
		|| request.hpoEngineId < kDcn401HpoDpEngineIdBase
		|| request.hpoEngineId >= kDcn401HpoDpEngineIdBase
			+ kDcn401HpoDpEngineCount
		|| (request.laneCount != 1 && request.laneCount != 2
			&& request.laneCount != 4)
		|| request.pixelClockKHz < 10 || request.ffePreset > 0x0f) {
		return false;
	}

	Dcn401AtomBiosTransmitterControlV17Payload decoded = {};
	decoded.phyId = request.transmitterIndex; // ATOM PHY A..D are 0..3.
	decoded.laneCount = request.laneCount;
	decoded.symbolClock10Khz = request.pixelClockKHz / 10;
	decoded.hpdSelect = request.hpdSource + 1; // ATOM HPD selectors are 1-based.
	decoded.digFrontEndSelect = 0; // DCN31/401 connects DIG FE in display HW.
	decoded.connectorObjectId = request.connectorObjectId & 0x00ff;
	decoded.hpoInstance = request.hpoEngineId - kDcn401HpoDpEngineIdBase;

	// bp_transmitter_control_action is intentionally a direct ATOM mapping:
	// DISABLE=0, ENABLE=1, SET_VOLTAGE_AND_PREEMPASIS=11.
	switch (request.action) {
		case Dcn401AtomBiosTransmitterAction::DisableOutput:
			decoded.action = 0;
			decoded.modeLaneSet = 5; // ATOM_ENCODER_MODE_DP_MST
			break;
		case Dcn401AtomBiosTransmitterAction::EnableOutput:
			decoded.action = 1;
			decoded.modeLaneSet = 5; // ATOM_ENCODER_MODE_DP_MST
			break;
		case Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis:
			decoded.action = 11;
			decoded.modeLaneSet = request.ffePreset;
			break;
		default:
			return false;
	}
	*payload = decoded;
	return true;
}


Dcn401HpoDpLinkControlWriter::Dcn401HpoDpLinkControlWriter(
	Dcn401AuxRegisterIo& io, const Dcn401HpoDpControlRegisterMap maps[4])
	:
	fIo(io)
{
	if (maps != nullptr)
		memcpy(fMaps, maps, sizeof(fMaps));
	else
		memset(fMaps, 0, sizeof(fMaps));
}


bool
Dcn401HpoDpLinkControlWriter::IsValid(uint8_t hpoEncoderInstance) const
{
	if (hpoEncoderInstance >= 4)
		return false;
	const Dcn401HpoDpControlRegisterMap& map = fMaps[hpoEncoderInstance];
	if (map.baseIndex >= 16 || map.clockControlRegister == 0
		|| map.controlRegister == 0 || map.statusRegister == 0
		|| map.clockEnableMask == 0 || map.statusMask == 0
		|| map.dphyResetMask == 0 || map.dphyEnableMask == 0
		|| map.precoderEnableMask == 0 || map.laneCountMask == 0
		|| map.laneCountShift >= 32
		|| (map.laneCountMask & ((uint32_t(1) << map.laneCountShift) - 1)) != 0) {
		return false;
	}
	const uint32_t laneField = map.laneCountMask >> map.laneCountShift;
	if ((laneField & (laneField + 1)) != 0)
		return false;
	if ((map.dphyResetMask & map.dphyEnableMask) != 0
		|| (map.dphyResetMask & map.precoderEnableMask) != 0
		|| (map.dphyResetMask & map.laneCountMask) != 0
		|| (map.dphyEnableMask & map.precoderEnableMask) != 0
		|| (map.dphyEnableMask & map.laneCountMask) != 0
		|| (map.precoderEnableMask & map.laneCountMask) != 0) {
		return false;
	}
	return true;
}


bool
Dcn401HpoDpLinkControlWriter::UpdateField(
	const Dcn401HpoDpControlRegisterMap& map, uint32_t registerIndex,
	uint32_t mask, uint32_t value)
{
	uint32_t current = 0;
	if (!fIo.Read32(map.baseIndex, registerIndex, &current))
		return false;
	current = (current & ~mask) | (value & mask);
	return fIo.Write32(map.baseIndex, registerIndex, current);
}


bool
Dcn401HpoDpLinkControlWriter::Enable(uint8_t hpoEncoderInstance,
	uint8_t laneCount)
{
	if (!IsValid(hpoEncoderInstance)
		|| (laneCount != 1 && laneCount != 2 && laneCount != 4)) {
		return false;
	}
	const Dcn401HpoDpControlRegisterMap& map = fMaps[hpoEncoderInstance];
	if (!fIo.Lock())
		return false;

	uint32_t status = 0;
	bool ok = fIo.Read32(map.baseIndex, map.statusRegister, &status);
	if (ok)
		ok = UpdateField(map, map.clockControlRegister,
			map.clockEnableMask, map.clockEnableMask);

	// Match dcn31_hpo_dp_link_enc_enable(): reset only when transitioning
	// from disabled to enabled, after enabling the link-encoder clock.
	if (ok && (status & map.statusMask) == 0) {
		ok = UpdateField(map, map.controlRegister, map.dphyResetMask,
			map.dphyResetMask);
		if (ok)
			ok = UpdateField(map, map.controlRegister, map.dphyResetMask, 0);
	}

	uint32_t laneValue = laneCount == 1 ? 0 : laneCount == 2 ? 1 : 3;
	const uint32_t controlMask = map.dphyEnableMask
		| map.precoderEnableMask | map.laneCountMask;
	const uint32_t controlValue = map.dphyEnableMask
		| map.precoderEnableMask | (laneValue << map.laneCountShift);
	if (ok)
		ok = UpdateField(map, map.controlRegister, controlMask, controlValue);

	if (!ok) {
		// Best-effort fail-safe rollback while the shared register lock is
		// still held. Do not hide the original failure.
		UpdateField(map, map.controlRegister, map.dphyEnableMask, 0);
		UpdateField(map, map.clockControlRegister, map.clockEnableMask, 0);
	}
	fIo.Unlock();
	return ok;
}


bool
Dcn401HpoDpLinkControlWriter::Disable(uint8_t hpoEncoderInstance)
{
	if (!IsValid(hpoEncoderInstance) || !fIo.Lock())
		return false;
	const Dcn401HpoDpControlRegisterMap& map = fMaps[hpoEncoderInstance];
	bool ok = UpdateField(map, map.controlRegister, map.dphyEnableMask, 0);
	if (ok)
		ok = UpdateField(map, map.clockControlRegister,
			map.clockEnableMask, 0);
	fIo.Unlock();
	return ok;
}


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


Dcn401AtomBiosV17TransmitterControlExecutor::
Dcn401AtomBiosV17TransmitterControlExecutor(
	Dcn401AtomBiosV17CommandTableRunner& runner,
	uint16_t commandTableOffset, uint8_t maxFfePreset)
	:
	fRunner(runner),
	fCommandTableOffset(commandTableOffset),
	fMaxFfePreset(maxFfePreset)
{
}


bool
Dcn401AtomBiosV17TransmitterControlExecutor::Execute(
	const Dcn401AtomBiosTransmitterControlRequest& request)
{
	if (fCommandTableOffset == 0
		|| (request.action
			== Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis
			&& !IsFfePresetSupported(request.ffePreset))) {
		return false;
	}

	Dcn401AtomBiosTransmitterControlV17Payload payload = {};
	if (!BuildDcn401AtomBiosV17TransmitterControlPayload(request,
			&payload)) {
		return false;
	}
	static_assert(sizeof(payload) == 60,
		"ATOMBIOS transmitter-control V1.7 payload must be 60 bytes");
	return fRunner.ExecuteCommandTable(fCommandTableOffset, &payload,
		(uint16_t)sizeof(payload));
}


bool
Dcn401AtomBiosV17TransmitterControlExecutor::IsFfePresetSupported(
	uint8_t preset) const
{
	return preset <= fMaxFfePreset;
}


Dcn401HpoDpPhyBackendImpl::Dcn401HpoDpPhyBackendImpl(
	Dcn401HpoDpPatternWriter& patternWriter,
	Dcn401HpoDpLinkControlWriter& linkControlWriter,
	Dcn401AtomBiosTransmitterControlExecutor& biosExecutor)
	:
	fPatternWriter(patternWriter),
	fLinkControlWriter(linkControlWriter),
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
	if (!ExecuteTransmitterControl(request))
		return false;
	if (fLinkControlWriter.Enable(context.hpoEncoderInstance,
			context.laneCount)) {
		return true;
	}

	// BIOS enabled the PHY but the HPO link encoder failed to enable.
	// Attempt to return the PHY to its disabled state.
	Dcn401AtomBiosTransmitterControlRequest disableRequest = {};
	if (BuildDcn401AtomBiosOutputRequest(context,
			Dcn401AtomBiosTransmitterAction::DisableOutput, &disableRequest)) {
		fBiosExecutor.Execute(disableRequest);
	}
	return false;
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
	if (!fBiosExecutor.Execute(request))
		return false;
	return fLinkControlWriter.Disable(context.hpoEncoderInstance);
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
		|| request.connectorObjectId == 0 || request.encoderObjectId == 0
		|| request.transmitterIndex >= 4
		|| request.hpoEngineId < kDcn401HpoDpEngineIdBase
		|| request.hpoEngineId >= kDcn401HpoDpEngineIdBase
			+ kDcn401HpoDpEngineCount
		|| request.hpdSource >= 4
		|| (request.laneCount != 1 && request.laneCount != 2
			&& request.laneCount != 4)
		|| request.pixelClockKHz == 0 || request.ffePreset > 0x0f) {
		return false;
	}
	return fBiosExecutor.Execute(request);
}

} // namespace amdgpu_rdna4
