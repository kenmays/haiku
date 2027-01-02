#include "../kernel/haiku_hpd_monitor.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeHpdMonitorRegisterIo : public Dcn401AuxRegisterIo {
public:
	FakeHpdMonitorRegisterIo() : fLocked(false)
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
		if (!fLocked || base != 2 || reg >= 0x1800 || value == nullptr)
			return false;
		*value = registers[reg];
		return true;
	}
	bool Write32(uint32_t base, uint32_t reg, uint32_t value)
	{
		if (!fLocked || base != 2 || reg >= 0x1800)
			return false;
		registers[reg] = value;
		return true;
	}
	void DelayMicroseconds(uint32_t) {}
	uint32_t registers[0x1800];
	bool fLocked;
};

int
main()
{
	FakeHpdMonitorRegisterIo io;
	HaikuDcn401HpdMonitor monitor;
	assert(!monitor.IsInitialized());
	assert(!monitor.Initialize(nullptr));
	assert(monitor.Initialize(&io));
	assert(monitor.IsInitialized());

	Dcn401HpdInterruptMap map = {};
	assert(BuildDcn401HpdInterruptMap(1, &map));
	io.registers[map.statusRegister] = map.senseDelayedMask;
	bool changed = false;
	bool connected = false;
	assert(monitor.Poll(1, &changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && connected);
	assert(monitor.Poll(1, &changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(!changed && connected);
	io.registers[map.statusRegister] = 0;
	assert(monitor.Poll(1, &changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && !connected);
	assert(monitor.Poll(4, &changed, &connected)
		== Dcn401HpdIrqStatus::InvalidArgument);
	monitor.Reset();
	assert(monitor.Poll(1, &changed, &connected) == Dcn401HpdIrqStatus::Ok);
	assert(changed && !connected);
	assert(monitor.Shutdown());
	assert(!monitor.IsInitialized());
	assert(monitor.Poll(1, &changed, &connected)
		== Dcn401HpdIrqStatus::InvalidArgument);

	return 0;
}
