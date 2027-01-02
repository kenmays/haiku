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



	Dp21Capabilities selectable = {};
	selectable.usableRates = Uhbr10 | Uhbr13_5;
	Dp21UhbrLinkConfig selectedConfig = {};
	assert(SelectDp21UhbrLinkConfig(selectable, 4, 4, 1000000000ULL,
		true, false, &selectedConfig) == Dp21LinkStatus::Ok);
	assert(selectedConfig.rate == Dp21UhbrLinkRate::Uhbr10);
	assert(selectedConfig.laneCount == 1);
	assert(selectedConfig.enhancedFraming && !selectedConfig.downspread);
	assert(SelectDp21UhbrLinkConfig(selectable, 4, 4,
		100000000000ULL, true, false, &selectedConfig)
		== Dp21LinkStatus::InsufficientBandwidth);
	assert(SelectDp21UhbrLinkConfig(selectable, 4, 4, 1,
		true, false, nullptr) == Dp21LinkStatus::InvalidArgument);

	Dp21Capabilities capabilities = {};
	capabilities.usableRates = Uhbr13_5;
	Dp21LinkConfig selected = {};
	assert(SelectDp21Link(capabilities, 4, 4, 1, &selected)
		== Dp21LinkStatus::Ok);
	Dp21UhbrLinkConfig fromSelection = {};
	assert(BuildDp21UhbrLinkConfig(selected, true, false, &fromSelection));
	assert(fromSelection.rate == Dp21UhbrLinkRate::Uhbr13_5);
	assert(fromSelection.laneCount == selected.laneCount);
	assert(fromSelection.enhancedFraming && !fromSelection.downspread);

	selected.rateMaskBit = 0x80;
	assert(!BuildDp21UhbrLinkConfig(selected, true, false, &fromSelection));
	config.laneCount = 3;
	assert(!BuildDp21UhbrDpcdLinkConfig(config, &dpcd));
	assert(!BuildDp21UhbrDpcdLinkConfig(config, nullptr));

	return 0;
}
