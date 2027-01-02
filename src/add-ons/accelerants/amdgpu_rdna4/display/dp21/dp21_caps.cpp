#include "dp21_caps.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kAllUhbrRates = Uhbr10 | Uhbr13_5 | Uhbr20;
static const uint8_t kCableUhbr10_20Mask = 0x03;
static const uint8_t kCableUhbr10Capable = 0x01;
static const uint8_t kCableUhbr10_20Capable = 0x02;
static const uint8_t kCableUhbr13_5 = 1 << 2;
static const uint8_t kCableTypeMask = 0x38;
static const uint8_t kCableTypeShift = 3;

} // anonymous namespace


uint64_t
GetUhbrLineCodedCapacity(uint8_t rateMaskBit)
{
	uint64_t rawBitsPerSecond = 0;
	switch (rateMaskBit) {
		case Uhbr10: rawBitsPerSecond = 10ULL * 1000000000ULL; break;
		case Uhbr13_5: rawBitsPerSecond = 135ULL * 100000000ULL; break;
		case Uhbr20: rawBitsPerSecond = 20ULL * 1000000000ULL; break;
		default: return 0;
	}

	// UHBR uses 128b/132b coding. This is a line-coded upper bound,
	// before FEC and any transport-specific overhead.
	return (rawBitsPerSecond / 132) * 128
		+ ((rawBitsPerSecond % 132) * 128) / 132;
}


void
DecodeDp21SourceCapabilities(uint32_t atomEncoderCaps,
	uint8_t validatedPhyRates, Dp21SourceCapabilities* capabilities)
{
	if (capabilities == nullptr)
		return;

	Dp21SourceCapabilities decoded = {};
	decoded.dp2Supported = (atomEncoderCaps & kAtomEncoderCapDp2) != 0;
	decoded.usbCConnector = (atomEncoderCaps & kAtomEncoderCapUsbC) != 0;

	if (decoded.dp2Supported) {
		if ((atomEncoderCaps & kAtomEncoderCapUhbr10) != 0)
			decoded.boardRates |= Uhbr10;
		if ((atomEncoderCaps & kAtomEncoderCapUhbr13_5) != 0)
			decoded.boardRates |= Uhbr13_5;
		if ((atomEncoderCaps & kAtomEncoderCapUhbr20) != 0)
			decoded.boardRates |= Uhbr20;
	}

	decoded.usableRates = decoded.boardRates & validatedPhyRates
		& (Uhbr10 | Uhbr13_5 | Uhbr20);
	*capabilities = decoded;
}


Dp21Status
DecodeDp21Capabilities(const Dp21SinkRegisters& registers,
	uint8_t sourceRates, Dp21Capabilities* capabilities)
{
	if (capabilities == nullptr)
		return Dp21Status::InvalidArgument;

	Dp21Capabilities decoded = {};
	if (registers.lttprCountRead && registers.lttprCount != 0) {
		*capabilities = decoded;
		return Dp21Status::LttprUnsupported;
	}
	if (!registers.channelCodingCapabilityRead
		|| (registers.channelCodingCapability & kDpCapAnsi128b132b) == 0) {
		*capabilities = decoded;
		return Dp21Status::NoUhbrRate;
	}
	// DPCD 0x2215 wire bit order is UHBR10=bit0,
	// UHBR20=bit1, UHBR13.5=bit2. Convert to normalized enum mask.
	decoded.sinkRates = 0;
	if (registers.supportedRates & (1 << 0))
		decoded.sinkRates |= Uhbr10;
	if (registers.supportedRates & (1 << 2))
		decoded.sinkRates |= Uhbr13_5;
	if (registers.supportedRates & (1 << 1))
		decoded.sinkRates |= Uhbr20;
	decoded.cableRates = kAllUhbrRates;

	if (registers.cableAttributesRead && registers.cableAttributes != 0) {
		const uint8_t cable = registers.cableAttributes;
		decoded.cableRates = 0;

		switch (cable & kCableUhbr10_20Mask) {
			case kCableUhbr10_20Capable:
				decoded.cableRates |= Uhbr20;
				// fall through
			case kCableUhbr10Capable:
				decoded.cableRates |= Uhbr10;
				break;
			default:
				break;
		}

		if ((cable & kCableUhbr13_5) != 0)
			decoded.cableRates |= Uhbr13_5;

		const uint8_t type = (cable & kCableTypeMask) >> kCableTypeShift;
		if (type <= CableTypeRetimerActive)
			decoded.cableType = (CableType)type;
		else
			decoded.cableType = CableTypeUnknown;
	}

	decoded.usableRates = decoded.sinkRates
		& decoded.cableRates & sourceRates & kAllUhbrRates;
	decoded.trainingAuxInterval = registers.trainingAuxInterval;
	decoded.lttprCount = registers.lttprCount;

	*capabilities = decoded;
	return decoded.usableRates != 0
		? Dp21Status::Ok : Dp21Status::NoUhbrRate;
}

} // namespace amdgpu_rdna4
