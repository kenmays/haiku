#include "../kernel/dcn401_gpio_route.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	AtomConnectorRouteInputs route = {};
	route.i2cConfig.rawId = 0x92;
	route.i2cConfig.present = true;
	route.i2cConfig.hardwareCapable = true;
	route.i2cConfig.hardwareEngineId = 1;
	route.i2cConfig.lineMux = 2;
	route.auxLineMux = 2;
	route.auxChannel = 3;
	route.hpdPinId = 3;
	route.hpdSource = 2;
	route.i2cGpio = {0x1234, 4, 5, 0x92};
	route.hpdGpio = {0x5678, 8, 9, 0x03};

	Dcn401GpioRouteRegisters registers = {};
	assert(BuildDcn401GpioRouteRegisters(route, &registers)
		== Dcn401GpioRouteStatus::Ok);
	// baseIndex 2 + regDC_GPIO_DDC3_A; MMIO conversion is deferred.
	assert(registers.ddc.baseIndex == 2);
	assert(registers.ddc.registerIndex == 0x28d9);
	assert(registers.ddc.dataMask == 0x00000100);
	assert(registers.ddc.clockMask == 0x00000001);
	assert(registers.ddc.yRegisterIndex == registers.ddc.registerIndex + 2);
	assert(registers.ddc.enableRegisterIndex == registers.ddc.registerIndex + 1);
	assert(registers.ddc.maskRegisterIndex == registers.ddc.registerIndex - 1);
	// baseIndex 2 + regDC_GPIO_HPD_A, HPD3 mask.
	assert(registers.hpd.baseIndex == 2);
	assert(registers.hpd.registerIndex == 0x28f5);
	assert(registers.hpd.dataMask == 0x00010000);
	assert(registers.hpd.clockMask == 0);
	assert(registers.hpdSource == 2);

	for (uint8_t line = 1; line <= 4; ++line) {
		route.auxLineMux = line - 1;
		route.auxChannel = line;
		route.i2cConfig.rawId = 0x90 | (line - 1);
		route.i2cConfig.lineMux = line - 1;
		route.i2cGpio.gpioId = route.i2cConfig.rawId;
		assert(BuildDcn401GpioRouteRegisters(route, &registers)
			== Dcn401GpioRouteStatus::Ok);
		assert(registers.ddc.registerIndex
			== uint32_t(0x28d1) + uint32_t(line - 1) * 4);
	}

	AtomConnectorRouteInputs invalidAux = route;
	invalidAux.auxLineMux = 1;
	assert(BuildDcn401GpioRouteRegisters(invalidAux, &registers)
		== Dcn401GpioRouteStatus::InvalidBiosGpioIdentity);

	AtomConnectorRouteInputs invalidI2c = route;
	invalidI2c.i2cConfig.hardwareEngineId = 2;
	assert(BuildDcn401GpioRouteRegisters(invalidI2c, &registers)
		== Dcn401GpioRouteStatus::InvalidBiosGpioIdentity);

	const uint32_t hpdMasks[4] = {
		0x00000001, 0x00000100, 0x00010000, 0x01000000
	};
	for (uint8_t source = 0; source < 4; ++source) {
		route.hpdSource = source;
		route.hpdPinId = source + 1;
		route.hpdGpio.gpioId = source + 1;
		assert(BuildDcn401GpioRouteRegisters(route, &registers)
			== Dcn401GpioRouteStatus::Ok);
		assert(registers.hpd.dataMask == hpdMasks[source]);
	}

	route.hpdSource = 2;
	route.hpdPinId = 3;
	route.hpdGpio.gpioId = 3;
	route.auxChannel = 5;
	assert(BuildDcn401GpioRouteRegisters(route, &registers)
		== Dcn401GpioRouteStatus::InvalidAuxChannel);
	route.auxLineMux = 2;
	route.auxChannel = 3;
	route.i2cConfig.rawId = 0x92;
	route.i2cConfig.lineMux = 2;
	route.i2cGpio.gpioId = 0x92;
	route.hpdSource = 4;
	route.hpdPinId = 5;
	assert(BuildDcn401GpioRouteRegisters(route, &registers)
		== Dcn401GpioRouteStatus::InvalidHpdSource);
	route.hpdSource = 0;
	route.hpdPinId = 1;
	assert(BuildDcn401GpioRouteRegisters(route, &registers)
		== Dcn401GpioRouteStatus::InvalidBiosGpioIdentity);

	return 0;
}
