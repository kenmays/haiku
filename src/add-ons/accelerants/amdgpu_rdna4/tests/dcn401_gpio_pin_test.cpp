#include "../kernel/dcn401_gpio_pin.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeGpioRegisterIo : public Dcn401AuxRegisterIo {
public:
	FakeGpioRegisterIo() : fLocked(false), fFailRead(false), fFailWrite(false)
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
		if (!fLocked || fFailRead || base != 2 || reg >= 0x3000
			|| value == nullptr)
			return false;
		*value = registers[reg];
		return true;
	}
	bool Write32(uint32_t base, uint32_t reg, uint32_t value)
	{
		if (!fLocked || fFailWrite || base != 2 || reg >= 0x3000)
			return false;
		registers[reg] = value;
		return true;
	}
	void DelayMicroseconds(uint32_t) {}

	uint32_t registers[0x3000];
	bool fLocked;
	bool fFailRead;
	bool fFailWrite;
};

int
main()
{
	Dcn401GpioRegisterPin pinRegisters = {};
	pinRegisters.baseIndex = 2;
	pinRegisters.registerIndex = 0x28d1;
	pinRegisters.dataMask = 0x100;
	pinRegisters.clockMask = 1;
	pinRegisters.yRegisterIndex = 0x28d3;
	pinRegisters.enableRegisterIndex = 0x28d2;
	pinRegisters.maskRegisterIndex = 0x28d0;

	FakeGpioRegisterIo io;
	io.registers[pinRegisters.registerIndex] = 0xa5a5a5a5;
	io.registers[pinRegisters.enableRegisterIndex] = 0x5a5a5a5a;
	io.registers[pinRegisters.maskRegisterIndex] = 0x12345678;
	io.registers[pinRegisters.yRegisterIndex] = 0x00000100;

	Dcn401GpioPinIo dataPin(io, pinRegisters, pinRegisters.dataMask);
	assert(dataPin.IsValid());
	assert(dataPin.Open(Dcn401GpioMode::Input) == Dcn401GpioPinStatus::Ok);
	assert(dataPin.Mode() == Dcn401GpioMode::Input);
	assert((io.registers[pinRegisters.enableRegisterIndex] & 0x100) == 0);
	assert((io.registers[pinRegisters.maskRegisterIndex] & 0x100) != 0);
	uint32_t value = 0;
	assert(dataPin.ReadValue(&value) == Dcn401GpioPinStatus::Ok);
	assert(value == 1);
	assert(dataPin.WriteValue(1) == Dcn401GpioPinStatus::InvalidMode);
	assert(dataPin.WriteValue(2) == Dcn401GpioPinStatus::InvalidArgument);

	assert(dataPin.ChangeMode(Dcn401GpioMode::FastOutput)
		== Dcn401GpioPinStatus::Ok);
	assert(dataPin.WriteValue(0) == Dcn401GpioPinStatus::Ok);
	assert((io.registers[pinRegisters.enableRegisterIndex] & 0x100) != 0);
	assert(dataPin.WriteValue(1) == Dcn401GpioPinStatus::Ok);
	assert((io.registers[pinRegisters.enableRegisterIndex] & 0x100) == 0);

	assert(dataPin.Close() == Dcn401GpioPinStatus::Ok);
	assert(io.registers[pinRegisters.registerIndex] == 0xa5a5a5a5);
	assert(io.registers[pinRegisters.enableRegisterIndex] == 0x5a5a5a5a);
	assert(io.registers[pinRegisters.maskRegisterIndex] == 0x12345678);
	assert(!dataPin.IsOpen());

	Dcn401GpioPinIo hpdPin(io, pinRegisters, 0x00010000);
	assert(hpdPin.IsValid());
	assert(hpdPin.Open(Dcn401GpioMode::Hardware) == Dcn401GpioPinStatus::Ok);
	assert((io.registers[pinRegisters.maskRegisterIndex] & 0x00010000) == 0);
	assert(hpdPin.Close() == Dcn401GpioPinStatus::Ok);

	Dcn401GpioPinIo invalidMask(io, pinRegisters, 0x00000101);
	assert(!invalidMask.IsValid());
	assert(invalidMask.Open(Dcn401GpioMode::Input)
		== Dcn401GpioPinStatus::InvalidArgument);

	return 0;
}
