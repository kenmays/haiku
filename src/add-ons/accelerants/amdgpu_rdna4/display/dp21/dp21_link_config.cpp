#include "dp21_link_config.h"

namespace amdgpu_rdna4 {

uint32_t
Dp21UhbrLinkRateToPixelClockKHz(Dp21UhbrLinkRate rate)
{
	switch (rate) {
		case Dp21UhbrLinkRate::Uhbr10:
			return 1000000;
		case Dp21UhbrLinkRate::Uhbr13_5:
			return 1350000;
		case Dp21UhbrLinkRate::Uhbr20:
			return 2000000;
	}
	return 0;
}


bool
BuildDp21UhbrDpcdLinkConfig(const Dp21UhbrLinkConfig& config,
	Dp21UhbrDpcdLinkConfig* dpcdConfig)
{
	if (dpcdConfig == nullptr
		|| (config.laneCount != 1 && config.laneCount != 2
			&& config.laneCount != 4)) {
		return false;
	}

	uint8_t bandwidthCode = 0;
	switch (config.rate) {
		case Dp21UhbrLinkRate::Uhbr10:
			bandwidthCode = 0x01;
			break;
		case Dp21UhbrLinkRate::Uhbr13_5:
			bandwidthCode = 0x04;
			break;
		case Dp21UhbrLinkRate::Uhbr20:
			bandwidthCode = 0x02;
			break;
		default:
			return false;
	}

	Dp21UhbrDpcdLinkConfig decoded = {};
	decoded.linkBandwidthSet = bandwidthCode;
	decoded.laneCountSet = config.laneCount
		| (config.enhancedFraming ? kDpLaneCountEnhancedFraming : 0);
	decoded.downspreadControl = config.downspread
		? kDpDownspread05Percent : 0;
	decoded.channelCodingSet = kDpSetAnsi128b132b;
	decoded.pixelClockKHz = Dp21UhbrLinkRateToPixelClockKHz(config.rate);
	if (decoded.pixelClockKHz == 0)
		return false;
	*dpcdConfig = decoded;
	return true;
}

} // namespace amdgpu_rdna4
