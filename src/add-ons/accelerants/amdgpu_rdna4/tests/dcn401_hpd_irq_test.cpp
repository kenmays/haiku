#include "../kernel/dcn401_hpd_irq.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeHpdRegisterIo : public Dcn401AuxRegisterIo {
public:
	FakeHpdRegisterIo()
		: fLocked(false), fFailRead(false), fFailWrite(false), fAckCount(0)
	{
		memset(registers, 0, sizeof(registers));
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
		if (!fLocked || fFailRead || base != 2 || reg >= 0x1800
			|| value == nullptr)
			return false;
		*value = registers[reg];
		return true;
	}
	bool Write32(uint32_t base, uint32_t reg, uint32_t value)
	{
		if (!fLocked || fFailWrite || base != 2 || reg >= 0x1800)
			return false;
		if (reg >= 0x175b && reg <= 0x1773 && ((reg - 0x175b) % 8) == 0
			&& (value & 1) != 0) {
			++fAckCount;
			registers[reg] = value & ~1U;
		} else {
			registers[reg] = value;
		}
		return true;
	}
	void DelayMicroseconds(uint32_t) {}

	uint32_t registers[0x1800];
	bool fLocked;
	bool fFailRead;
	bool fFailWrite;
	uint32_t fAckCount;
};

int
main()
{
	for (uint8_t source = 0; source < 4; ++source) {
		Dcn401HpdInterruptMap map = {};
		assert(BuildDcn401HpdInterruptMap(source, &map));
		assert(map.baseIndex == 2);
		assert(map.statusRegister == uint32_t(0x175a) + uint32_t(source) * 8);
		assert(map.controlRegister == map.statusRegister + 1);
		assert(map.filterRegister == map.statusRegister + 4);
		assert(map.hpdSource == source);
	}
	Dcn401HpdInterruptMap invalid = {};
	assert(!BuildDcn401HpdInterruptMap(4, &invalid));
	assert(!BuildDcn401HpdInterruptMap(0, nullptr));

	Dcn401HpdInterruptMap map = {};
	assert(BuildDcn401HpdInterruptMap(2, &map));
	FakeHpdRegisterIo io;
	Dcn401HpdInterruptController hpd(io, map);
	assert(hpd.IsValid());

	io.registers[map.controlRegister] = 0x80000000;
	assert(hpd.SetEnabled(true) == Dcn401HpdIrqStatus::Ok);
	assert((io.registers[map.controlRegister] & map.interruptEnableMask) != 0);
	assert((io.registers[map.controlRegister] & 0x80000000) != 0);
	assert(hpd.SetEnabled(false) == Dcn401HpdIrqStatus::Ok);
	assert((io.registers[map.controlRegister] & map.interruptEnableMask) == 0);
	assert(hpd.SetEnabled(true) == Dcn401HpdIrqStatus::Ok);

	io.registers[map.filterRegister] = 0xa50055aa;
	assert(hpd.SetFilterCounts(0x12, 0x34) == Dcn401HpdIrqStatus::Ok);
	assert((io.registers[map.filterRegister] & map.connectDelayMask) == 0x12);
	assert((io.registers[map.filterRegister] & map.disconnectDelayMask)
		== (0x34U << 20));
	assert((io.registers[map.filterRegister] & 0xf0000000) == 0xa0000000);

	io.registers[map.statusRegister] = map.senseDelayedMask;
	bool connected = false;
	assert(hpd.ReadSenseDelayed(&connected) == Dcn401HpdIrqStatus::Ok);
	assert(connected);
	assert(hpd.AcknowledgeAndRearm(&connected) == Dcn401HpdIrqStatus::Ok);
	assert(connected);
	assert(io.fAckCount == 1);
	assert((io.registers[map.controlRegister] & map.interruptEnableMask) != 0);
	assert((io.registers[map.controlRegister]
		& map.interruptPolarityMask) == 0);

	io.registers[map.statusRegister] = 0;
	assert(hpd.AcknowledgeAndRearm(&connected) == Dcn401HpdIrqStatus::Ok);
	assert(!connected);
	assert(io.fAckCount == 2);
	assert((io.registers[map.controlRegister]
		& map.interruptPolarityMask) != 0);

	Dcn401HpdPollingService poller(hpd);
	io.registers[map.statusRegister] = map.senseDelayedMask;
	bool changed = false;
	assert(poller.Poll(&changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && connected);
	assert(poller.Poll(&changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(!changed && connected);
	io.registers[map.statusRegister] = 0;
	assert(poller.Poll(&changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && !connected);
	poller.Reset();
	assert(poller.Poll(&changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && !connected);
	assert(poller.Poll(nullptr, &connected)
		== Dcn401HpdIrqStatus::InvalidArgument);

	io.fFailRead = true;
	assert(hpd.ReadSenseDelayed(&connected)
		== Dcn401HpdIrqStatus::RegisterIoError);
	io.fFailRead = false;
	io.fFailWrite = true;
	assert(hpd.SetEnabled(true) == Dcn401HpdIrqStatus::RegisterIoError);

	return 0;
}
