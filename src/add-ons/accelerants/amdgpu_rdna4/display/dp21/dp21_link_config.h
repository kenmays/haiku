/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DP 2.x UHBR sink link configuration encoding.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_LINK_CONFIG_H
#define HAIKU_AMDGPU_RDNA4_DP21_LINK_CONFIG_H

#include <stdint.h>

#include "dp21_link.h"

namespace amdgpu_rdna4 {

static const uint32_t kDpLinkBandwidthSetAddress = 0x100;
static const uint32_t kDpLaneCountSetAddress = 0x101;
static const uint32_t kDpDownspreadControlAddress = 0x107;
static const uint32_t kDpMainLinkChannelCodingSetAddress = 0x108;

static const uint8_t kDpLaneCountEnhancedFraming = 1 << 7;
static const uint8_t kDpDownspread05Percent = 1 << 4;
static const uint8_t kDpSetAnsi128b132b = 1 << 1;

enum class Dp21UhbrLinkRate : uint8_t {
	Uhbr10,
	Uhbr13_5,
	Uhbr20
};

struct Dp21UhbrLinkConfig {
	Dp21UhbrLinkRate rate;
	uint8_t laneCount;
	bool enhancedFraming;
	bool downspread;
};

struct Dp21UhbrDpcdLinkConfig {
	uint8_t linkBandwidthSet;
	uint8_t laneCountSet;
	uint8_t downspreadControl;
	uint8_t channelCodingSet;
	uint32_t pixelClockKHz;
};

bool BuildDp21UhbrDpcdLinkConfig(const Dp21UhbrLinkConfig& config,
	Dp21UhbrDpcdLinkConfig* dpcdConfig);
uint32_t Dp21UhbrLinkRateToPixelClockKHz(Dp21UhbrLinkRate rate);
Dp21LinkStatus SelectDp21UhbrLinkConfig(
	const Dp21Capabilities& capabilities, uint8_t sourceLaneCount,
	uint8_t sinkLaneCount, uint64_t requiredPayloadBps,
	bool enhancedFraming, bool downspread, Dp21UhbrLinkConfig* config);
bool BuildDp21UhbrLinkConfig(const Dp21LinkConfig& selected,
	bool enhancedFraming, bool downspread, Dp21UhbrLinkConfig* config);

} // namespace amdgpu_rdna4

#endif
