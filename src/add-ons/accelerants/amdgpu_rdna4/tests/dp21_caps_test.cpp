#include "../display/dp21/dp21_caps.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	Dp21Capabilities caps = {};
	Dp21SinkRegisters registers = {};

	// Sink advertises UHBR10/13.5/20. Unknown cable data leaves the
	// rate set unconstrained; source limits it to UHBR10 and 13.5.
	registers.supportedRates = Uhbr10 | Uhbr13_5 | Uhbr20;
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
