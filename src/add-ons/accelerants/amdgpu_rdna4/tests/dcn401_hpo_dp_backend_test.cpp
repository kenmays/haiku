#include "../kernel/dcn401_hpo_dp_backend.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeHpoRegisterIo : public Dcn401AuxRegisterIo {
public:
	FakeHpoRegisterIo()
		: fLocked(false), fFailRead(false), fFailWrite(false), writeCount(0)
	{
		memset(registers, 0, sizeof(registers));
		memset(writeLog, 0, sizeof(writeLog));
	}

	bool Lock()
	{
		if (fLocked)
			return false;
		fLocked = true;
		return true;
	}

	void Unlock() { fLocked = false; }

	bool Read32(uint32_t base, uint32_t reg, uint32_t* value)
	{
		if (!fLocked || fFailRead || base != 2 || reg >= 0x4000
			|| value == nullptr) {
			return false;
		}
		*value = registers[reg];
		return true;
	}

	bool Write32(uint32_t base, uint32_t reg, uint32_t value)
	{
		if (!fLocked || fFailWrite || base != 2 || reg >= 0x4000)
			return false;
		registers[reg] = value;
		if (writeCount < 64)
			writeLog[writeCount] = reg;
		++writeCount;
		return true;
	}

	void DelayMicroseconds(uint32_t) {}

	uint32_t registers[0x4000];
	bool fLocked;
	bool fFailRead;
	bool fFailWrite;
	uint32_t writeCount;
	uint32_t writeLog[64];
};

class FakeAtomBiosExecutor : public Dcn401AtomBiosTransmitterControlExecutor {
public:
	FakeAtomBiosExecutor() : fMaxPreset(12), fExecuteCount(0) {}

	bool IsFfePresetSupported(uint8_t preset) const
	{
		return preset <= fMaxPreset;
	}

	bool Execute(const Dcn401AtomBiosTransmitterControlRequest& request)
	{
		++fExecuteCount;
		fLastRequest = request;
		return true;
	}

	uint8_t fMaxPreset;
	uint32_t fExecuteCount;
	Dcn401AtomBiosTransmitterControlRequest fLastRequest;
};

int
main()
{
	Dcn401HpoDpPatternRegisterMap patternMaps[4] = {};
	assert(Dcn401Navi48HpoDpPatternRegisterMaps(patternMaps));
	const uint32_t expectedControl[4] = {
		0x36b4, 0x3788, 0x385c, 0x3930
	};
	for (uint8_t i = 0; i < 4; ++i) {
		assert(patternMaps[i].baseIndex == 2);
		assert(patternMaps[i].controlRegister == expectedControl[i]);
		assert(patternMaps[i].modeMask == 0x30);
		assert(patternMaps[i].modeShift == 4);
		assert(patternMaps[i].modeTps1 == 0);
		assert(patternMaps[i].modeTps2 == 1);
		assert(patternMaps[i].modeLinkActive == 2);
	}

	Dcn401HpoDpControlRegisterMap controlMaps[4] = {};
	assert(Dcn401Navi48HpoDpControlRegisterMaps(controlMaps));
	const uint32_t expectedClock[4] = {
		0x369f, 0x3773, 0x3847, 0x391b
	};
	const uint32_t expectedStatus[4] = {
		0x36b5, 0x3789, 0x385d, 0x3931
	};
	for (uint8_t i = 0; i < 4; ++i) {
		assert(controlMaps[i].baseIndex == 2);
		assert(controlMaps[i].clockControlRegister == expectedClock[i]);
		assert(controlMaps[i].controlRegister == expectedControl[i]);
		assert(controlMaps[i].statusRegister == expectedStatus[i]);
		assert(controlMaps[i].clockEnableMask == 0x1);
		assert(controlMaps[i].statusMask == 0x1);
		assert(controlMaps[i].dphyResetMask == 0x2);
		assert(controlMaps[i].dphyEnableMask == 0x1);
		assert(controlMaps[i].precoderEnableMask == 0x4);
		assert(controlMaps[i].laneCountMask == 0x300);
		assert(controlMaps[i].laneCountShift == 8);
	}

	FakeHpoRegisterIo io;
	Dcn401HpoDpPatternWriter patternWriter(io, patternMaps);
	Dcn401HpoDpLinkControlWriter linkControlWriter(io, controlMaps);
	assert(patternWriter.IsValid(0) && patternWriter.IsValid(3));
	assert(linkControlWriter.IsValid(0) && linkControlWriter.IsValid(3));
	assert(!patternWriter.IsValid(4));
	assert(!linkControlWriter.IsValid(4));

	// DP2 link-mode enum values: TPS1=0, TPS2=1, active=2.
	io.registers[patternMaps[2].controlRegister] = 0xa5a500f8;
	assert(patternWriter.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));
	assert(io.registers[patternMaps[2].controlRegister] == 0xa5a500c8);
	assert(patternWriter.SetPattern(2, Dp21UhbrTrainingPattern::Tps2Cds));
	assert(io.registers[patternMaps[2].controlRegister] == 0xa5a500d8);
	assert(patternWriter.SetPattern(2, Dp21UhbrTrainingPattern::Disabled));
	assert(io.registers[patternMaps[2].controlRegister] == 0xa5a500e8);

	// Link enable: clock first, reset pulse only from disabled, then DPHY.
	io.registers[controlMaps[1].statusRegister] = 0;
	io.registers[controlMaps[1].clockControlRegister] = 0x80000010;
	io.registers[controlMaps[1].controlRegister] = 0x5a5a0000;
	io.writeCount = 0;
	assert(linkControlWriter.Enable(1, 4));
	assert(io.writeCount == 4);
	assert(io.writeLog[0] == controlMaps[1].clockControlRegister);
	assert(io.writeLog[1] == controlMaps[1].controlRegister);
	assert(io.writeLog[2] == controlMaps[1].controlRegister);
	assert(io.writeLog[3] == controlMaps[1].controlRegister);
	assert((io.registers[controlMaps[1].clockControlRegister] & 1) == 1);
	assert((io.registers[controlMaps[1].controlRegister] & 0x305) == 0x305);
	assert((io.registers[controlMaps[1].controlRegister] & 0x2) == 0);

	// Already enabled: no reset pulse; lane count still updates.
	io.registers[controlMaps[1].statusRegister] = 1;
	io.writeCount = 0;
	assert(linkControlWriter.Enable(1, 2));
	assert(io.writeCount == 2);
	assert((io.registers[controlMaps[1].controlRegister] & 0x300) == 0x100);
	assert(linkControlWriter.Disable(1));
	assert((io.registers[controlMaps[1].controlRegister] & 1) == 0);
	assert((io.registers[controlMaps[1].clockControlRegister] & 1) == 0);
	assert(!linkControlWriter.Enable(1, 3));

	FakeAtomBiosExecutor executor;
	Dcn401HpoDpPhyBackendImpl backend(patternWriter, linkControlWriter,
		executor);
	assert(backend.SetHpoTrainingPattern(1, Dp21UhbrTrainingPattern::Tps2));
	assert(backend.IsFfePresetSupported(12));
	assert(!backend.IsFfePresetSupported(13));

	Dcn401AtomBiosTransmitterControlRequest request = {};
	request.action = Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis;
	request.signal = Dcn401AtomBiosSignal::DisplayPortMst;
	request.connectorObjectId = 0x3101;
	request.encoderObjectId = 0x211e;
	request.transmitterIndex = 0;
	request.hpdSource = 1;
	request.hpoEngineId = kDcn401HpoDpEngineIdBase + 1;
	request.laneCount = 4;
	request.pixelClockKHz = 1000000;
	request.ffePreset = 3;

	Dcn401AtomBiosTransmitterControlV17Payload payload = {};
	assert(BuildDcn401AtomBiosV17TransmitterControlPayload(request, &payload));
	assert(payload.phyId == 0);
	assert(payload.action == 11);
	assert(payload.modeLaneSet == 3);
	assert(payload.laneCount == 4);
	assert(payload.symbolClock10Khz == 100000);
	assert(payload.hpdSelect == 2);
	assert(payload.digFrontEndSelect == 0);
	assert(payload.connectorObjectId == 1);
	assert(payload.hpoInstance == 1);
	assert(payload.reserved1 == 0 && payload.skipPhySscReduction == 0);
	assert(payload.reserved2[0] == 0 && payload.reserved2[1] == 0);
	for (uint8_t i = 0; i < 11; ++i)
		assert(payload.reserved3[i] == 0);

	Dcn401AtomBiosTransmitterControlRequest payloadEnable = request;
	payloadEnable.action = Dcn401AtomBiosTransmitterAction::EnableOutput;
	payloadEnable.ffePreset = 0;
	assert(BuildDcn401AtomBiosV17TransmitterControlPayload(payloadEnable,
		&payload));
	assert(payload.action == 1 && payload.modeLaneSet == 5);
	Dcn401AtomBiosTransmitterControlRequest payloadDisable = payloadEnable;
	payloadDisable.action = Dcn401AtomBiosTransmitterAction::DisableOutput;
	assert(BuildDcn401AtomBiosV17TransmitterControlPayload(payloadDisable,
		&payload));
	assert(payload.action == 0 && payload.modeLaneSet == 5);

	Dcn401AtomBiosTransmitterControlRequest invalidPayload = request;
	invalidPayload.connectorObjectId = 0x3100;
	assert(!BuildDcn401AtomBiosV17TransmitterControlPayload(invalidPayload,
		&payload));
	invalidPayload = request;
	invalidPayload.hpoEngineId = 6;
	assert(!BuildDcn401AtomBiosV17TransmitterControlPayload(invalidPayload,
		&payload));

	assert(backend.ExecuteTransmitterControl(request));
	assert(executor.fExecuteCount == 1);
	assert(executor.fLastRequest.ffePreset == 3);

	Dcn401HpoDpPhyContext context = {};
	context.hpoEncoderInstance = 1;
	context.hpoEngineId = kDcn401HpoDpEngineIdBase + 1;
	context.connectorObjectId = 0x3101;
	context.encoderObjectId = 0x211e;
	context.transmitterIndex = 0;
	context.hpdSource = 1;
	context.laneCount = 4;
	context.pixelClockKHz = 1000000;
	Dp21UhbrLinkConfig linkConfig = {
		Dp21UhbrLinkRate::Uhbr10, 4, true, false
	};
	io.registers[controlMaps[1].statusRegister] = 0;
	assert(backend.EnableHpoDpOutput(context, linkConfig));
	assert(executor.fExecuteCount == 2);
	assert((io.registers[controlMaps[1].controlRegister] & 0x305) == 0x305);
	assert(executor.fLastRequest.action
		== Dcn401AtomBiosTransmitterAction::EnableOutput);
	assert(executor.fLastRequest.connectorObjectId == 0x3101);
	assert(executor.fLastRequest.encoderObjectId == 0x211e);
	assert(executor.fLastRequest.hpoEngineId
		== kDcn401HpoDpEngineIdBase + 1);
	assert(executor.fLastRequest.pixelClockKHz == 1000000);

	assert(backend.DisableHpoDpOutput(context));
	assert(executor.fExecuteCount == 3);
	assert((io.registers[controlMaps[1].controlRegister] & 1) == 0);
	assert((io.registers[controlMaps[1].clockControlRegister] & 1) == 0);
	assert(executor.fLastRequest.action
		== Dcn401AtomBiosTransmitterAction::DisableOutput);

	Dcn401AtomBiosTransmitterControlRequest invalidRequest = request;
	invalidRequest.hpdSource = 4;
	assert(!backend.ExecuteTransmitterControl(invalidRequest));
	invalidRequest = request;
	invalidRequest.hpoEngineId = 6;
	assert(!backend.ExecuteTransmitterControl(invalidRequest));
	assert(executor.fExecuteCount == 3);

	io.fFailRead = true;
	assert(!patternWriter.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));
	assert(!linkControlWriter.Enable(1, 4));
	io.fFailRead = false;
	io.fFailWrite = true;
	assert(!patternWriter.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));
	assert(!linkControlWriter.Disable(1));

	return 0;
}
