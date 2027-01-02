#include "../display/dp21/dp21_link.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	Dp21Capabilities caps = {};
	caps.usableRates = Uhbr10 | Uhbr13_5 | Uhbr20;
	Dp21LinkConfig link = {};

	assert(SelectDp21Link(caps, 4, 4, 9000000000ULL, &link)
		== Dp21LinkStatus::Ok);
	assert(link.laneCount == 1);
	assert(link.rateMaskBit == Uhbr10);

	assert(SelectDp21Link(caps, 4, 2, 19000000000ULL, &link)
		== Dp21LinkStatus::Ok);
	assert(link.laneCount == 2);
	assert(link.rateMaskBit == Uhbr10);

	assert(SelectDp21Link(caps, 4, 4, 70000000000ULL, &link)
		== Dp21LinkStatus::Ok);
	assert(link.laneCount == 4);
	assert(link.rateMaskBit == Uhbr20);

	caps.usableRates = 0;
	assert(SelectDp21Link(caps, 4, 4, 1000000000ULL, &link)
		== Dp21LinkStatus::NoUsableRate);
	assert(SelectDp21Link(caps, 3, 4, 1000000000ULL, &link)
		== Dp21LinkStatus::InvalidArgument);

	return 0;
}
