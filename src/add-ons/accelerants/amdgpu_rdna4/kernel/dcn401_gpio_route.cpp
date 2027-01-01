#include "dcn401_gpio_route.h"

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kDcn401RegisterBaseInst0Seg2 = 0x000034c0;
static const uint32_t kDcn401DdcRegisterOffsets[4] = {
	0x28d1, 0x28d5, 0x28d9, 0x28dd
};
static const uint32_t kDcn401HpdRegisterOffset = 0x28f5;
static const uint32_t kDcn401DdcDataMask = 0x00000100;
static const uint32_t kDcn401DdcClockMask = 0x00000001;
static const uint32_t kDcn401HpdMasks[4] = {
	0x00000001, 0x00000100, 0x00010000, 0x01000000
};

static Dcn401GpioRegisterPin
MakePin(uint32_t registerIndex, uint32_t dataMask, uint32_t clockMask)
{
	Dcn401GpioRegisterPin pin = {};
	pin.registerIndex = registerIndex;
	pin.dataMask = dataMask;
	pin.clockMask = clockMask;
	pin.yRegisterIndex = registerIndex + 2;
	pin.enableRegisterIndex = registerIndex + 1;
	pin.maskRegisterIndex = registerIndex - 1;
	return pin;
}

} // anonymous namespace


Dcn401GpioRouteStatus
BuildDcn401GpioRouteRegisters(const AtomConnectorRouteInputs& route,
	Dcn401GpioRouteRegisters* result)
{
	if (result == nullptr)
		return Dcn401GpioRouteStatus::InvalidArgument;
	if (route.auxChannel == 0 || route.auxChannel > 4)
		return Dcn401GpioRouteStatus::InvalidAuxChannel;
	if (route.hpdSource >= 4 || route.hpdPinId != route.hpdSource + 1)
		return Dcn401GpioRouteStatus::InvalidHpdSource;

	// The connector's I2C record and GPIO LUT entry must describe the same
	// complete hardware/software GPIO identity. The upstream parser compares
	// the HW-capable, engine-ID and line-mux fields independently.
	const bool hardwareCapable = (route.i2cConfig.rawId & 0x80) != 0;
	const bool i2cConfigMatches = route.i2cConfig.present
		&& route.i2cConfig.hardwareCapable == hardwareCapable
		&& (hardwareCapable
			? (route.i2cConfig.hardwareEngineId
					== ((route.i2cConfig.rawId >> 4) & 0x07)
					&& route.i2cConfig.lineMux
						== (route.i2cConfig.rawId & 0x0f))
			: (route.i2cConfig.softwareI2cId
					== (route.i2cConfig.rawId & 0x7f)));
	if (!i2cConfigMatches
		|| route.auxLineMux != (route.i2cConfig.rawId & 0x0f)
		|| route.auxChannel != route.auxLineMux + 1
		|| route.i2cConfig.rawId != route.i2cGpio.gpioId
		|| route.hpdPinId != route.hpdGpio.gpioId
		|| route.i2cGpio.gpioBitshift >= 32
		|| route.i2cGpio.gpioMaskBitshift >= 32
		|| route.hpdGpio.gpioBitshift >= 32
		|| route.hpdGpio.gpioMaskBitshift >= 32) {
		return Dcn401GpioRouteStatus::InvalidBiosGpioIdentity;
	}

	const uint32_t ddcRegister = kDcn401RegisterBaseInst0Seg2
		+ kDcn401DdcRegisterOffsets[route.auxChannel - 1];
	const uint32_t hpdRegister = kDcn401RegisterBaseInst0Seg2
		+ kDcn401HpdRegisterOffset;

	Dcn401GpioRouteRegisters decoded = {};
	decoded.ddc = MakePin(ddcRegister, kDcn401DdcDataMask,
		kDcn401DdcClockMask);
	decoded.hpd = MakePin(hpdRegister,
		kDcn401HpdMasks[route.hpdSource], 0);
	decoded.ddcLine = route.auxChannel;
	decoded.hpdSource = route.hpdSource;
	*result = decoded;
	return Dcn401GpioRouteStatus::Ok;
}

} // namespace amdgpu_rdna4
