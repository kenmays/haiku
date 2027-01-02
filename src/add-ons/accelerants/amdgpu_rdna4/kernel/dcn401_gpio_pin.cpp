#include "dcn401_gpio_pin.h"

namespace amdgpu_rdna4 {

namespace {

static bool
GetMaskShift(uint32_t mask, uint8_t* shift)
{
	if (mask == 0 || shift == nullptr || (mask & (mask - 1)) != 0)
		return false;
	uint8_t value = 0;
	while ((mask & 1) == 0) {
		mask >>= 1;
		++value;
	}
	*shift = value;
	return true;
}

} // anonymous namespace


Dcn401GpioPinIo::Dcn401GpioPinIo(Dcn401AuxRegisterIo& io,
	const Dcn401GpioRegisterPin& registers, uint32_t signalMask)
	:
	fIo(io),
	fRegisters(registers),
	fSignalMask(signalMask),
	fShift(0),
	fSavedA(0),
	fSavedEnable(0),
	fSavedMask(0),
	fMode(Dcn401GpioMode::Unknown),
	fOpen(false)
{
	(void)GetMaskShift(fSignalMask, &fShift);
}


bool
Dcn401GpioPinIo::IsValid() const
{
	uint8_t shift = 0;
	return fRegisters.baseIndex < 16
		&& fRegisters.registerIndex > 0
		&& fRegisters.yRegisterIndex == fRegisters.registerIndex + 2
		&& fRegisters.enableRegisterIndex == fRegisters.registerIndex + 1
		&& fRegisters.maskRegisterIndex == fRegisters.registerIndex - 1
		&& GetMaskShift(fSignalMask, &shift);
}


bool
Dcn401GpioPinIo::ReadRegister(uint32_t registerIndex, uint32_t* value)
{
	return fIo.Read32(fRegisters.baseIndex, registerIndex, value);
}


bool
Dcn401GpioPinIo::WriteField(uint32_t registerIndex, uint32_t value)
{
	uint32_t current = 0;
	if (!ReadRegister(registerIndex, &current))
		return false;
	current = (current & ~fSignalMask)
		| ((value << fShift) & fSignalMask);
	return fIo.Write32(fRegisters.baseIndex, registerIndex, current);
}


bool
Dcn401GpioPinIo::ReadField(uint32_t registerIndex, uint32_t* value)
{
	if (value == nullptr)
		return false;
	uint32_t current = 0;
	if (!ReadRegister(registerIndex, &current))
		return false;
	*value = (current & fSignalMask) >> fShift;
	return true;
}


bool
Dcn401GpioPinIo::RestoreRegisters()
{
	const bool maskRestored = WriteField(fRegisters.maskRegisterIndex,
		fSavedMask);
	const bool aRestored = WriteField(fRegisters.registerIndex, fSavedA);
	const bool enableRestored = WriteField(fRegisters.enableRegisterIndex,
		fSavedEnable);
	return maskRestored && aRestored && enableRestored;
}


bool
Dcn401GpioPinIo::ConfigureMode(Dcn401GpioMode mode)
{
	switch (mode) {
		case Dcn401GpioMode::Input:
			return WriteField(fRegisters.enableRegisterIndex, 0)
				&& WriteField(fRegisters.maskRegisterIndex, 1);
		case Dcn401GpioMode::Output:
		case Dcn401GpioMode::FastOutput:
			return WriteField(fRegisters.registerIndex, 0)
				&& WriteField(fRegisters.maskRegisterIndex, 1);
		case Dcn401GpioMode::Hardware:
			return WriteField(fRegisters.maskRegisterIndex, 0);
		default:
			return false;
	}
}


Dcn401GpioPinStatus
Dcn401GpioPinIo::Open(Dcn401GpioMode mode)
{
	if (!IsValid())
		return Dcn401GpioPinStatus::InvalidArgument;
	if (fOpen)
		return Dcn401GpioPinStatus::Busy;
	if (mode == Dcn401GpioMode::Unknown)
		return Dcn401GpioPinStatus::InvalidMode;
	if (!fIo.Lock())
		return Dcn401GpioPinStatus::Busy;

	uint32_t savedA = 0;
	uint32_t savedEnable = 0;
	uint32_t savedMask = 0;
	const bool readOk = ReadField(fRegisters.registerIndex, &savedA)
		&& ReadField(fRegisters.enableRegisterIndex, &savedEnable)
		&& ReadField(fRegisters.maskRegisterIndex, &savedMask);
	if (!readOk) {
		fIo.Unlock();
		return Dcn401GpioPinStatus::RegisterIoError;
	}

	fSavedA = savedA;
	fSavedEnable = savedEnable;
	fSavedMask = savedMask;
	if (!ConfigureMode(mode)) {
		(void)RestoreRegisters();
		fIo.Unlock();
		return Dcn401GpioPinStatus::RegisterIoError;
	}
	fMode = mode;
	fOpen = true;
	fIo.Unlock();
	return Dcn401GpioPinStatus::Ok;
}


Dcn401GpioPinStatus
Dcn401GpioPinIo::ChangeMode(Dcn401GpioMode mode)
{
	if (!fOpen)
		return Dcn401GpioPinStatus::NotOpen;
	if (mode == Dcn401GpioMode::Unknown)
		return Dcn401GpioPinStatus::InvalidMode;
	if (!fIo.Lock())
		return Dcn401GpioPinStatus::Busy;
	uint32_t oldA = 0;
	uint32_t oldEnable = 0;
	uint32_t oldMask = 0;
	const bool readOk = ReadField(fRegisters.registerIndex, &oldA)
		&& ReadField(fRegisters.enableRegisterIndex, &oldEnable)
		&& ReadField(fRegisters.maskRegisterIndex, &oldMask);
	if (!readOk) {
		fIo.Unlock();
		return Dcn401GpioPinStatus::RegisterIoError;
	}
	const bool success = ConfigureMode(mode);
	if (success) {
		fMode = mode;
	} else {
		(void)WriteField(fRegisters.maskRegisterIndex, oldMask);
		(void)WriteField(fRegisters.registerIndex, oldA);
		(void)WriteField(fRegisters.enableRegisterIndex, oldEnable);
	}
	fIo.Unlock();
	return success ? Dcn401GpioPinStatus::Ok
		: Dcn401GpioPinStatus::RegisterIoError;
}


Dcn401GpioPinStatus
Dcn401GpioPinIo::ReadValue(uint32_t* value)
{
	if (value == nullptr)
		return Dcn401GpioPinStatus::InvalidArgument;
	if (!fOpen)
		return Dcn401GpioPinStatus::NotOpen;
	if (!fIo.Lock())
		return Dcn401GpioPinStatus::Busy;
	const bool success = ReadField(fRegisters.yRegisterIndex, value);
	fIo.Unlock();
	return success ? Dcn401GpioPinStatus::Ok
		: Dcn401GpioPinStatus::RegisterIoError;
}


Dcn401GpioPinStatus
Dcn401GpioPinIo::WriteValue(uint32_t value)
{
	if (!fOpen)
		return Dcn401GpioPinStatus::NotOpen;
	if (value > 1)
		return Dcn401GpioPinStatus::InvalidArgument;
	if (fMode != Dcn401GpioMode::Output
		&& fMode != Dcn401GpioMode::FastOutput) {
		return Dcn401GpioPinStatus::InvalidMode;
	}
	if (!fIo.Lock())
		return Dcn401GpioPinStatus::Busy;
	const bool success = fMode == Dcn401GpioMode::FastOutput
		? WriteField(fRegisters.enableRegisterIndex, value == 0)
		: WriteField(fRegisters.registerIndex, value != 0);
	fIo.Unlock();
	return success ? Dcn401GpioPinStatus::Ok
		: Dcn401GpioPinStatus::RegisterIoError;
}


Dcn401GpioPinStatus
Dcn401GpioPinIo::Close()
{
	if (!fOpen)
		return Dcn401GpioPinStatus::NotOpen;
	if (!fIo.Lock())
		return Dcn401GpioPinStatus::Busy;
	const bool success = RestoreRegisters();
	fIo.Unlock();
	if (!success)
		return Dcn401GpioPinStatus::RegisterIoError;
	fMode = Dcn401GpioMode::Unknown;
	fOpen = false;
	return Dcn401GpioPinStatus::Ok;
}


bool
Dcn401GpioPinIo::IsOpen() const
{
	return fOpen;
}


Dcn401GpioMode
Dcn401GpioPinIo::Mode() const
{
	return fMode;
}

} // namespace amdgpu_rdna4
