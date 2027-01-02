#include "../display/dp21/dp21_caps.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	Dp21SourceCapabilities source = {};
	const uint32_t allBoardCaps = kAtomEncoderCapDp2
		| kAtomEncoderCapUhbr10 | kAtomEncoderCapUhbr13_5
		| kAtomEncoderCapUhbr20 | kAtomEncoderCapUsbC;
	DecodeDp21SourceCapabilities(allBoardCaps,
		Uhbr10 | Uhbr13_5, &source);
	assert(source.dp2Supported);
	assert(source.usbCConnector);
	assert(source.boardRates == (Uhbr10 | Uhbr13_5 | Uhbr20));
	assert(source.usableRates == (Uhbr10 | Uhbr13_5));

	// UHBR flags without the DP2 qualification bit are not accepted.
	DecodeDp21SourceCapabilities(kAtomEncoderCapUhbr10
		| kAtomEncoderCapUhbr20, Uhbr10 | Uhbr20, &source);
	assert(!source.dp2Supported);
	assert(source.boardRates == 0);
	assert(source.usableRates == 0);

	// Board flags alone cannot exceed the validated source-PHY mask.
	DecodeDp21SourceCapabilities(allBoardCaps, Uhbr10, &source);
	assert(source.usableRates == Uhbr10);
	DecodeDp21SourceCapabilities(allBoardCaps, 0, &source);
	assert(source.usableRates == 0);
	DecodeDp21SourceCapabilities(allBoardCaps, Uhbr20, nullptr);

	Dp21Capabilities caps = {};
	Dp21SinkRegisters registers = {};
	registers.channelCodingCapability = kDpCapAnsi128b132b;
	registers.channelCodingCapabilityRead = true;

	// Verify the DPCD wire mapping independently with one-hot values:
	// bit 0 = UHBR10, bit 1 = UHBR20, bit 2 = UHBR13.5.
	registers.supportedRates = 0x01;
	registers.cableAttributesRead = true;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::Ok);
	assert(caps.sinkRates == Uhbr10);
	registers.lttprCountRead = true;
	registers.lttprCount = 1;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::LttprUnsupported);
	assert(caps.usableRates == 0);
	registers.lttprCountRead = false;
	registers.lttprCount = 0;

	registers.channelCodingCapabilityRead = false;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::NoUhbrRate);
	registers.channelCodingCapabilityRead = true;
	registers.channelCodingCapability = 0x01;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::NoUhbrRate);
	registers.channelCodingCapability = kDpCapAnsi128b132b;


	registers.supportedRates = 0x02;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::Ok);
	assert(caps.sinkRates == Uhbr20);

	registers.supportedRates = 0x04;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::Ok);
	assert(caps.sinkRates == Uhbr13_5);

	// Sink advertises all three rates. Unknown cable data leaves the
	// rate set unconstrained; source limits it to UHBR10 and 13.5.
	registers.supportedRates = 0x07;
	registers.cableAttributesRead = true;
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5, &caps)
		== Dp21Status::Ok);
	assert(caps.usableRates == (Uhbr10 | Uhbr13_5));

	// Cable advertises UHBR10 and UHBR13.5 but not UHBR20.
	registers.cableAttributes = 0x01 | (1 << 2) | (1 << 3);
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::Ok);
	assert(caps.usableRates == (Uhbr10 | Uhbr13_5));
	assert(caps.cableType == CableTypePassive);

	// Cable advertises UHBR10/20 and UHBR13.5.
	registers.cableAttributes = 0x02 | (1 << 2);
	assert(DecodeDp21Capabilities(registers, Uhbr10 | Uhbr13_5 | Uhbr20,
		&caps) == Dp21Status::Ok);
	assert(caps.usableRates == (Uhbr10 | Uhbr13_5 | Uhbr20));

	// No intersection: must not claim UHBR operation.
	registers.cableAttributes = 0x01;
	assert(DecodeDp21Capabilities(registers, Uhbr20, &caps)
		== Dp21Status::NoUhbrRate);

	assert(GetUhbrLineCodedCapacity(Uhbr10) == 9696969696ULL);
	assert(GetUhbrLineCodedCapacity(Uhbr13_5) == 13090909090ULL);
	assert(GetUhbrLineCodedCapacity(Uhbr20) == 19393939393ULL);
	assert(GetUhbrLineCodedCapacity(0) == 0);
	assert(DecodeDp21Capabilities(registers, Uhbr20, nullptr)
		== Dp21Status::InvalidArgument);

	return 0;
}
