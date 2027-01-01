/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Safe masked DCN401 GPIO pin operations over the shared MMIO register IO.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_GPIO_PIN_H
#define HAIKU_AMDGPU_RDNA4_DCN401_GPIO_PIN_H

#include "dcn401_gpio_route.h"
#include "../../display/dp21/dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

enum class Dcn401GpioMode : uint8_t {
	Unknown,
	Input,
	Output,
	FastOutput,
	Hardware
};

enum class Dcn401GpioPinStatus : uint8_t {
	Ok,
	InvalidArgument,
	Busy,
	RegisterIoError,
	InvalidMode,
	NotOpen
};

class Dcn401GpioPinIo {
public:
	Dcn401GpioPinIo(Dcn401AuxRegisterIo& io,
		const Dcn401GpioRegisterPin& registers, uint32_t signalMask);

	bool IsValid() const;
	Dcn401GpioPinStatus Open(Dcn401GpioMode mode);
	Dcn401GpioPinStatus ChangeMode(Dcn401GpioMode mode);
	Dcn401GpioPinStatus ReadValue(uint32_t* value);
	Dcn401GpioPinStatus WriteValue(uint32_t value);
	Dcn401GpioPinStatus Close();
	bool IsOpen() const;
	Dcn401GpioMode Mode() const;

private:
	bool ReadRegister(uint32_t registerIndex, uint32_t* value);
	bool WriteField(uint32_t registerIndex, uint32_t value);
	bool ReadField(uint32_t registerIndex, uint32_t* value);
	bool ConfigureMode(Dcn401GpioMode mode);
	bool RestoreRegisters();

	Dcn401AuxRegisterIo& fIo;
	Dcn401GpioRegisterPin fRegisters;
	uint32_t fSignalMask;
	uint8_t fShift;
	uint32_t fSavedA;
	uint32_t fSavedEnable;
	uint32_t fSavedMask;
	Dcn401GpioMode fMode;
	bool fOpen;
};

} // namespace amdgpu_rdna4

#endif
