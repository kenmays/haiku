#include "../kernel/dcn401_hpo_dp_backend.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeHpoRegisterIo : public Dcn401AuxRegisterIo {
public:
	FakeHpoRegisterIo() : fLocked(false), fFailRead(false), fFailWrite(false),
		writeCount(0)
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
			|| value == nullptr)
			return false;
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
	Dcn401HpoDpPatternRegisterMap maps[4] = {};
	assert(Dcn401Navi48HpoDpPatternRegisterMaps(maps));
	assert(maps[0].controlRegister == 0x36b4);
	assert(maps[1].controlRegister == 0x3788);
	assert(maps[2].controlRegister == 0x385c);
	assert(maps[3].controlRegister == 0x3930);
	for (uint8_t i = 0; i < 4; ++i) {
		assert(maps[i].baseIndex == 2);
		assert(maps[i].modeMask == 0x30);
		assert(maps[i].modeShift == 4);
		assert(maps[i].modeTps1 == 0);
		assert(maps[i].modeTps2 == 1);
		assert(maps[i].modeLinkActive == 2);
	}
	FakeHpoRegisterIo io;
	Dcn401HpoDpPatternWriter writer(io, maps);
	assert(writer.IsValid(0) && writer.IsValid(3));
	assert(!writer.IsValid(4));

	io.registers[maps[2].controlRegister] = 0xa5a500f8;
	assert(writer.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));
	assert(io.registers[maps[2].controlRegister] == 0xa5a500f9);
	assert(writer.SetPattern(2, Dp21UhbrTrainingPattern::Tps2Cds));
	assert(io.registers[maps[2].controlRegister] == 0xa5a500fa);
	assert(writer.SetPattern(2, Dp21UhbrTrainingPattern::Disabled));
	assert(io.registers[maps[2].controlRegister] == 0xa5a500f8);

	FakeAtomBiosExecutor executor;
	Dcn401HpoDpPhyBackendImpl backend(writer, executor);
	assert(backend.SetHpoTrainingPattern(1,
		Dp21UhbrTrainingPattern::Tps2));
	assert(backend.IsFfePresetSupported(12));
	assert(!backend.IsFfePresetSupported(13));

	Dcn401AtomBiosTransmitterControlRequest request = {};
	request.action = Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis;
	request.signal = Dcn401AtomBiosSignal::DisplayPortMst;
	request.encoderObjectId = 0x211e;
	request.transmitterIndex = 0;
	request.hpdSource = 1;
	request.hpoEngineId = 6;
	request.laneCount = 4;
	request.pixelClockKHz = 1000000;
	request.ffePreset = 3;
	assert(backend.ExecuteTransmitterControl(request));
	assert(executor.fExecuteCount == 1);
	assert(executor.fLastRequest.ffePreset == 3);
	Dcn401HpoDpPhyContext context = {};
	context.hpoEncoderInstance = 1;
	context.hpoEngineId = 5;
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
	assert(executor.fExecuteCount == 3);

	io.fFailRead = true;
	assert(!writer.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));
	io.fFailRead = false;
	io.fFailWrite = true;
	assert(!writer.SetPattern(2, Dp21UhbrTrainingPattern::Tps1));

	return 0;
}
