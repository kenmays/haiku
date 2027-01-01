#include "../display/dp21/dp21_link_config.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	Dp21UhbrLinkConfig config = {
		Dp21UhbrLinkRate::Uhbr10, 4, true, false
	};
	Dp21UhbrDpcdLinkConfig dpcd = {};
	assert(BuildDp21UhbrDpcdLinkConfig(config, &dpcd));
	assert(dpcd.linkBandwidthSet == 0x01);
	assert(dpcd.laneCountSet == 0x84);
	assert(dpcd.downspreadControl == 0);
	assert(dpcd.channelCodingSet == 0x02);
	assert(dpcd.pixelClockKHz == 1000000);

	config.rate = Dp21UhbrLinkRate::Uhbr13_5;
	config.laneCount = 2;
	config.enhancedFraming = false;
	config.downspread = true;
	assert(BuildDp21UhbrDpcdLinkConfig(config, &dpcd));
	assert(dpcd.linkBandwidthSet == 0x04);
	assert(dpcd.laneCountSet == 2);
	assert(dpcd.downspreadControl == 0x10);
	assert(dpcd.pixelClockKHz == 1350000);

	config.rate = Dp21UhbrLinkRate::Uhbr20;
	config.laneCount = 1;
	assert(BuildDp21UhbrDpcdLinkConfig(config, &dpcd));
	assert(dpcd.linkBandwidthSet == 0x02);
	assert(dpcd.laneCountSet == 1);
	assert(dpcd.pixelClockKHz == 2000000);

	config.laneCount = 3;
	assert(!BuildDp21UhbrDpcdLinkConfig(config, &dpcd));
	assert(!BuildDp21UhbrDpcdLinkConfig(config, nullptr));

	return 0;
}
