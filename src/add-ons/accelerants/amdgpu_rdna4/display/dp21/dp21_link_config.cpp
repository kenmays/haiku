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

	// DP_LINK_BW_SET codes from the DP 2.x DPCD definitions:
	// UHBR10=0x01, UHBR13.5=0x04, UHBR20=0x02.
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


Dp21LinkStatus
SelectDp21UhbrLinkConfig(const Dp21Capabilities& capabilities,
	uint8_t sourceLaneCount, uint8_t sinkLaneCount,
	uint64_t requiredPayloadBps, bool enhancedFraming, bool downspread,
	Dp21UhbrLinkConfig* config)
{
	if (config == nullptr)
		return Dp21LinkStatus::InvalidArgument;
	Dp21LinkConfig selected = {};
	const Dp21LinkStatus status = SelectDp21Link(capabilities,
		sourceLaneCount, sinkLaneCount, requiredPayloadBps, &selected);
	if (status != Dp21LinkStatus::Ok)
		return status;
	return BuildDp21UhbrLinkConfig(selected, enhancedFraming, downspread,
		config) ? Dp21LinkStatus::Ok : Dp21LinkStatus::InvalidArgument;
}


bool
BuildDp21UhbrLinkConfig(const Dp21LinkConfig& selected,
	bool enhancedFraming, bool downspread, Dp21UhbrLinkConfig* config)
{
	if (config == nullptr
		|| (selected.laneCount != 1 && selected.laneCount != 2
			&& selected.laneCount != 4)) {
		return false;
	}

	Dp21UhbrLinkRate rate;
	switch (selected.rateMaskBit) {
		case Uhbr10:
			rate = Dp21UhbrLinkRate::Uhbr10;
			break;
		case Uhbr13_5:
			rate = Dp21UhbrLinkRate::Uhbr13_5;
			break;
		case Uhbr20:
			rate = Dp21UhbrLinkRate::Uhbr20;
			break;
		default:
			return false;
	}

	const uint64_t expectedCapacity =
		GetUhbrLineCodedCapacity(selected.rateMaskBit) * selected.laneCount;
	if (expectedCapacity == 0
		|| selected.lineCodedCapacityBps != expectedCapacity) {
		return false;
	}

	Dp21UhbrLinkConfig decoded = {};
	decoded.rate = rate;
	decoded.laneCount = selected.laneCount;
	decoded.enhancedFraming = enhancedFraming;
	decoded.downspread = downspread;
	*config = decoded;
	return true;
}

} // namespace amdgpu_rdna4
