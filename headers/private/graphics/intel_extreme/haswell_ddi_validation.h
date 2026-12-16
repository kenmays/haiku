/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_DDI_VALIDATION_H
#define HASWELL_DDI_VALIDATION_H

#include <SupportDefs.h>


// DisplayPort uses 8b/10b encoding on Haswell. link_clock_khz is the
// symbol clock (for example, 270000 for HBR), so the usable payload is
// lanes * link_clock_khz * 8 bits per second-clock unit.
inline bool
haswell_ddi_dp_bandwidth_is_valid(uint32 pixel_clock_khz, uint32 bits_per_pixel,
	uint32 lanes, uint32 link_clock_khz)
{
	if (pixel_clock_khz == 0 || bits_per_pixel == 0
		|| (lanes != 1 && lanes != 2 && lanes != 4)
		|| (link_clock_khz != 162000 && link_clock_khz != 270000
			&& link_clock_khz != 540000)) {
		return false;
	}

	uint64 required = (uint64)pixel_clock_khz * bits_per_pixel;
	uint64 available = (uint64)lanes * link_clock_khz * 8;
	return required <= available;
}


// Haswell DDI clock-selection fields. These values match the register
// definitions in the Haswell display PRM and the Linux i915 HSW clock decoder.
#define HASWELL_DDI_PORT_CLK_SEL_MASK		(7u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_2700	(0u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350	(1u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_810	(2u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_SPLL		(3u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_WRPLL1		(4u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_WRPLL2		(5u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_NONE		(7u << 29)
#define HASWELL_DDI_PLL_ENABLE			(1u << 31)
#define HASWELL_DDI_LCPLL_LOCK			(1u << 30)
#define HASWELL_DDI_SPLL_FREQ_MASK		(3u << 26)
#define HASWELL_DDI_SPLL_FREQ_810		(0u << 26)
#define HASWELL_DDI_SPLL_FREQ_1350		(1u << 26)
#define HASWELL_DDI_SPLL_FREQ_2700		(2u << 26)
#define HASWELL_DDI_WRPLL_REF_MASK		(3u << 28)
#define HASWELL_DDI_WRPLL_REF_SSC		(1u << 28)
#define HASWELL_DDI_WRPLL_REF_NON_SSC		(2u << 28)
#define HASWELL_DDI_WRPLL_REF_LCPLL		(3u << 28)
#define HASWELL_DDI_WRPLL_REF_DIV_MASK		0xffu
#define HASWELL_DDI_WRPLL_POST_MASK		(0x3fu << 8)
#define HASWELL_DDI_WRPLL_POST_SHIFT		8
#define HASWELL_DDI_WRPLL_FB_MASK		(0xffu << 16)
#define HASWELL_DDI_WRPLL_FB_SHIFT		16

// Return the DP link symbol clock in kHz from the live Haswell DDI clock
// selection and PLL register values. A zero result means the register state
// is disabled, malformed, or not a recognized Haswell clock configuration.
inline bool
haswell_ddi_link_clock_khz(uint32 portClockSelection, uint32 lcpllControl,
	uint32 spllControl, uint32 wrpll1Control, uint32 wrpll2Control,
	uint32* _linkClockKHz)
{
	if (_linkClockKHz == NULL)
		return false;
	*_linkClockKHz = 0;

	uint32 linkClockKHz = 0;
	switch (portClockSelection & HASWELL_DDI_PORT_CLK_SEL_MASK) {
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_2700:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 540000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 270000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_810:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 162000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_SPLL:
			if ((spllControl & HASWELL_DDI_PLL_ENABLE) == 0)
				return false;
			switch (spllControl & HASWELL_DDI_SPLL_FREQ_MASK) {
				case HASWELL_DDI_SPLL_FREQ_810:
					linkClockKHz = 162000;
					break;
				case HASWELL_DDI_SPLL_FREQ_1350:
					linkClockKHz = 270000;
					break;
				case HASWELL_DDI_SPLL_FREQ_2700:
					linkClockKHz = 540000;
					break;
				default:
					return false;
			}
			break;
		case HASWELL_DDI_PORT_CLK_SEL_WRPLL1:
		case HASWELL_DDI_PORT_CLK_SEL_WRPLL2: {
			uint32 wrpllControl = (portClockSelection
				& HASWELL_DDI_PORT_CLK_SEL_MASK)
				== HASWELL_DDI_PORT_CLK_SEL_WRPLL1
				? wrpll1Control : wrpll2Control;
			if ((wrpllControl & HASWELL_DDI_PLL_ENABLE) == 0)
				return false;

			uint32 reference = wrpllControl & HASWELL_DDI_WRPLL_REF_MASK;
			uint32 referenceClockMHz;
			if (reference == HASWELL_DDI_WRPLL_REF_SSC
				|| reference == HASWELL_DDI_WRPLL_REF_NON_SSC) {
				referenceClockMHz = 135;
			} else if (reference == HASWELL_DDI_WRPLL_REF_LCPLL) {
				referenceClockMHz = 2700;
			} else {
				return false;
			}

			uint32 r = wrpllControl & HASWELL_DDI_WRPLL_REF_DIV_MASK;
			uint32 p = (wrpllControl & HASWELL_DDI_WRPLL_POST_MASK)
				>> HASWELL_DDI_WRPLL_POST_SHIFT;
			uint32 n = (wrpllControl & HASWELL_DDI_WRPLL_FB_MASK)
				>> HASWELL_DDI_WRPLL_FB_SHIFT;
			if (r == 0 || p == 0 || n == 0)
				return false;

			// i915's HSW decoder computes the WRPLL output as
			// refclk(MHz) * N * 100 / (P * R), then doubles it
			// to obtain the DDI link clock.
			uint64 numerator = (uint64)referenceClockMHz * n * 200;
			uint64 denominator = (uint64)p * r;
			uint64 result = numerator / denominator;
			if (result == 0 || result > 540000)
				return false;
			linkClockKHz = (uint32)result;
			break;
		}
		default:
			return false;
	}

	*_linkClockKHz = linkClockKHz;
	return true;
}


// Native DPCD receiver capability bytes (DisplayPort 1.x).
#define HASWELL_DPCD_REVISION_1_0		0x10
#define HASWELL_DPCD_REVISION_1_4		0x14
#define HASWELL_DPCD_MAX_LINK_RATE		0x01
#define HASWELL_DPCD_MAX_LANE_COUNT		0x02
#define HASWELL_DPCD_TRAINING_AUX_RD_INTERVAL	0x0e
#define HASWELL_DPCD_LINK_BW_SET			0x100
#define HASWELL_DPCD_LANE_COUNT_SET		0x101
#define HASWELL_DPCD_TRAINING_PATTERN_SET	0x102
#define HASWELL_DPCD_TRAINING_LANE0_SET	0x103
#define HASWELL_DPCD_TPS3_SUPPORTED		(1u << 6)
#define HASWELL_DPCD_ENHANCED_FRAME_ENABLE	(1u << 7)
#define HASWELL_DPCD_TRAINING_PATTERN_DISABLE	0
#define HASWELL_DPCD_TRAINING_PATTERN_1		1
#define HASWELL_DPCD_TRAINING_PATTERN_2		2
#define HASWELL_DPCD_TRAINING_PATTERN_3		3
#define HASWELL_DPCD_ENHANCED_FRAME_CAP	(1u << 7)
#define HASWELL_DPCD_LANE_COUNT_MASK		0x1f
#define HASWELL_DPCD_LINK_RATE_RBR		0x06
#define HASWELL_DPCD_LINK_RATE_HBR		0x0a
#define HASWELL_DPCD_LINK_RATE_HBR2		0x14

struct haswell_dpcd_capabilities {
	uint8 revision;
	uint8 maxLinkRate;
	uint8 maxLaneCount;
	bool enhancedFraming;
	bool tps3Supported;
};

// TRAINING_AUX_RD_INTERVAL is expressed in 4 ms units for nonzero
// values. Zero has legacy 100 us clock-recovery and 400 us channel-EQ
// delays. DP 1.4 keeps the 100 us clock-recovery delay even when nonzero.
#define HASWELL_DPCD_TRAINING_AUX_RD_INTERVAL_MASK 0x7f
#define HASWELL_DP_TRAINING_CR_DELAY_US 100
#define HASWELL_DP_TRAINING_EQ_DELAY_US 400

inline bool
haswell_dpcd_training_delays(uint8 revision, uint8 auxReadInterval,
	uint32* _clockRecoveryDelayUs, uint32* _channelEqDelayUs)
{
	if (_clockRecoveryDelayUs == NULL || _channelEqDelayUs == NULL
		|| revision < HASWELL_DPCD_REVISION_1_0
		|| revision > HASWELL_DPCD_REVISION_1_4)
		return false;

	uint8 interval = auxReadInterval
		& HASWELL_DPCD_TRAINING_AUX_RD_INTERVAL_MASK;
	if (interval > 4)
		return false;

	if (interval == 0) {
		*_clockRecoveryDelayUs = HASWELL_DP_TRAINING_CR_DELAY_US;
		*_channelEqDelayUs = HASWELL_DP_TRAINING_EQ_DELAY_US;
		return true;
	}

	*_clockRecoveryDelayUs = revision >= 0x14
		? HASWELL_DP_TRAINING_CR_DELAY_US : interval * 4000;
	*_channelEqDelayUs = interval * 4000;
	return true;
}


// Build the two-byte sink LINK_BW_SET / LANE_COUNT_SET payload. This helper
// only encodes standard 1.x rates; it does not imply that link training ran.
inline bool
haswell_dpcd_link_configuration(uint32 linkClockKHz, uint32 lanes,
	bool enhancedFraming, uint8* _configuration)
{
	if (_configuration == NULL || (lanes != 1 && lanes != 2 && lanes != 4))
		return false;

	uint8 rate;
	switch (linkClockKHz) {
		case 162000:
			rate = HASWELL_DPCD_LINK_RATE_RBR;
			break;
		case 270000:
			rate = HASWELL_DPCD_LINK_RATE_HBR;
			break;
		case 540000:
			rate = HASWELL_DPCD_LINK_RATE_HBR2;
			break;
		default:
			return false;
	}
	_configuration[0] = rate;
	_configuration[1] = (uint8)lanes
		| (enhancedFraming ? HASWELL_DPCD_ENHANCED_FRAME_ENABLE : 0);
	return true;
}


// DPCD TRAINING_PATTERN_SET uses bit 5 to disable scrambling during
// TPS1/2/3. The source DP_TP_CTL pattern encoding is a separate field.
// Haswell DP_TP_CTL pattern field encodings. PAT3 is 4, unlike the
// sink's DPCD TRAINING_PATTERN_3 value of 3.
#define HASWELL_DP_TP_CTL_PATTERN_1		(0U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_2		(1U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_3		(4U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_NORMAL	(3U << 8)

#define HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE (1u << 5)

inline bool
haswell_dpcd_training_pattern(uint32 linkClockKHz, bool tps3Supported,
	bool clockRecovery, uint8* _sinkPattern, uint32* _sourcePattern)
{
	if (_sinkPattern == NULL || _sourcePattern == NULL
		|| (linkClockKHz != 162000 && linkClockKHz != 270000
			&& linkClockKHz != 540000))
		return false;

	uint8 sinkPattern;
	uint32 sourcePattern;
	if (clockRecovery) {
		sinkPattern = HASWELL_DPCD_TRAINING_PATTERN_1;
		sourcePattern = HASWELL_DP_TP_CTL_PATTERN_1;
	} else if (linkClockKHz == 540000 && tps3Supported) {
		sinkPattern = HASWELL_DPCD_TRAINING_PATTERN_3;
		sourcePattern = HASWELL_DP_TP_CTL_PATTERN_3;
	} else {
		sinkPattern = HASWELL_DPCD_TRAINING_PATTERN_2;
		sourcePattern = HASWELL_DP_TP_CTL_PATTERN_2;
	}

	*_sinkPattern = sinkPattern | HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE;
	*_sourcePattern = sourcePattern;
	return true;
}


// Parse the first three bytes returned by a native DPCD read at address 0.
// Unknown revisions, rate codes, and lane encodings fail closed.
inline bool
haswell_dpcd_parse_capabilities(const uint8* data, size_t length,
	haswell_dpcd_capabilities* _capabilities)
{
	if (data == NULL || _capabilities == NULL || length < 3)
		return false;
	if (data[0] < HASWELL_DPCD_REVISION_1_0
		|| data[0] > HASWELL_DPCD_REVISION_1_4)
		return false;
	if (data[1] != HASWELL_DPCD_LINK_RATE_RBR
		&& data[1] != HASWELL_DPCD_LINK_RATE_HBR
		&& data[1] != HASWELL_DPCD_LINK_RATE_HBR2)
		return false;

	uint8 lanes = data[2] & HASWELL_DPCD_LANE_COUNT_MASK;
	if (lanes != 1 && lanes != 2 && lanes != 4)
		return false;

	_capabilities->revision = data[0];
	_capabilities->maxLinkRate = data[1];
	_capabilities->maxLaneCount = lanes;
	_capabilities->enhancedFraming =
		(data[2] & HASWELL_DPCD_ENHANCED_FRAME_CAP) != 0;
	_capabilities->tps3Supported =
		(data[2] & HASWELL_DPCD_TPS3_SUPPORTED) != 0;
	return true;
}

// Select the least expensive legal standard DP configuration that satisfies
// the requested payload, bounded by both source and sink capabilities.
// sourceMaxLinkRate is a DPCD-style rate code (0x06/0x0a/0x14).
inline bool
haswell_dpcd_select_link(uint32 pixelClockKHz, uint32 bitsPerPixel,
	uint8 sourceMaxLinkRate, uint8 sourceMaxLanes,
	const haswell_dpcd_capabilities& sink, uint32* _linkClockKHz,
	uint32* _lanes)
{
	if (pixelClockKHz == 0 || bitsPerPixel == 0 || _linkClockKHz == NULL
		|| _lanes == NULL)
		return false;

	uint32 sourceRate = sourceMaxLinkRate == HASWELL_DPCD_LINK_RATE_HBR2
		? 540000 : sourceMaxLinkRate == HASWELL_DPCD_LINK_RATE_HBR
		? 270000 : sourceMaxLinkRate == HASWELL_DPCD_LINK_RATE_RBR
		? 162000 : 0;
	uint32 sinkRate = sink.maxLinkRate == HASWELL_DPCD_LINK_RATE_HBR2
		? 540000 : sink.maxLinkRate == HASWELL_DPCD_LINK_RATE_HBR
		? 270000 : sink.maxLinkRate == HASWELL_DPCD_LINK_RATE_RBR
		? 162000 : 0;
	if (sourceRate == 0 || sinkRate == 0
		|| (sourceMaxLanes != 1 && sourceMaxLanes != 2 && sourceMaxLanes != 4)
		|| (sink.maxLaneCount != 1 && sink.maxLaneCount != 2
			&& sink.maxLaneCount != 4))
		return false;

	uint32 maxRate = sourceRate < sinkRate ? sourceRate : sinkRate;
	uint32 maxLanes = sourceMaxLanes < sink.maxLaneCount
		? sourceMaxLanes : sink.maxLaneCount;
	const uint32 rates[] = {162000, 270000, 540000};
	const uint32 laneCounts[] = {1, 2, 4};
	for (size_t r = 0; r < sizeof(rates) / sizeof(rates[0]); r++) {
		if (rates[r] > maxRate)
			continue;
		for (size_t l = 0; l < sizeof(laneCounts) / sizeof(laneCounts[0]); l++) {
			if (laneCounts[l] > maxLanes)
				continue;
			if (haswell_ddi_dp_bandwidth_is_valid(pixelClockKHz,
				bitsPerPixel, laneCounts[l], rates[r])) {
				*_linkClockKHz = rates[r];
				*_lanes = laneCounts[l];
				return true;
			}
		}
	}
	return false;
}


// DPCD link-status register block and lane-status fields (DP 1.x).
#define HASWELL_DPCD_LANE0_1_STATUS		0x202
#define HASWELL_DPCD_LANE2_3_STATUS		0x203
#define HASWELL_DPCD_LANE_ALIGN_STATUS_UPDATED	0x204
#define HASWELL_DPCD_ADJUST_REQUEST_LANE0_1	0x206
#define HASWELL_DPCD_ADJUST_REQUEST_LANE2_3	0x207
#define HASWELL_DPCD_LANE_CR_DONE		(1u << 0)
#define HASWELL_DPCD_LANE_CHANNEL_EQ_DONE	(1u << 1)
#define HASWELL_DPCD_LANE_SYMBOL_LOCKED	(1u << 2)
#define HASWELL_DPCD_INTERLANE_ALIGN_DONE	(1u << 0)
#define HASWELL_DPCD_ADJUST_VOLTAGE_MASK	0x03
#define HASWELL_DPCD_ADJUST_PREEMPHASIS_MASK	0x0c

inline uint8
haswell_dpcd_lane_status(const uint8* status, uint32 lane)
{
	if (status == NULL || lane >= 4)
		return 0;
	uint8 pair = status[lane / 2];
	return (lane & 1) != 0 ? pair >> 4 : pair & 0x0f;
}

inline bool
haswell_dpcd_clock_recovery_done(const uint8* status, uint32 lanes)
{
	if (status == NULL || (lanes != 1 && lanes != 2 && lanes != 4))
		return false;
	for (uint32 lane = 0; lane < lanes; lane++) {
		if ((haswell_dpcd_lane_status(status, lane)
			& HASWELL_DPCD_LANE_CR_DONE) == 0)
			return false;
	}
	return true;
}

inline bool
haswell_dpcd_channel_eq_done(const uint8* status, uint8 alignStatus,
	uint32 lanes)
{
	if (!haswell_dpcd_clock_recovery_done(status, lanes)
		|| (alignStatus & HASWELL_DPCD_INTERLANE_ALIGN_DONE) == 0)
		return false;
	const uint8 required = HASWELL_DPCD_LANE_CHANNEL_EQ_DONE
		| HASWELL_DPCD_LANE_SYMBOL_LOCKED;
	for (uint32 lane = 0; lane < lanes; lane++) {
		if ((haswell_dpcd_lane_status(status, lane) & required) != required)
			return false;
	}
	return true;
}

struct haswell_dp_lane_adjustment {
	uint8 voltageSwing;
	uint8 preEmphasis;
};

inline bool
haswell_dpcd_lane_adjustment(const uint8* adjust, uint32 lane,
	haswell_dp_lane_adjustment* _adjustment)
{
	if (adjust == NULL || _adjustment == NULL || lane >= 4)
		return false;
	uint8 pair = adjust[lane / 2];
	uint8 request = (lane & 1) != 0 ? pair >> 4 : pair & 0x0f;
	uint8 voltage = request & HASWELL_DPCD_ADJUST_VOLTAGE_MASK;
	uint8 preEmphasis = (request & HASWELL_DPCD_ADJUST_PREEMPHASIS_MASK) >> 2;
	// DP 1.x source limits: voltage swing + pre-emphasis may not exceed 3.
	if (voltage > 3 || preEmphasis > 3 || voltage + preEmphasis > 3)
		return false;
	_adjustment->voltageSwing = voltage;
	_adjustment->preEmphasis = preEmphasis;
	return true;
}


#define HASWELL_DPCD_TRAINING_VOLTAGE_MASK	0x03
#define HASWELL_DPCD_TRAINING_MAX_SWING		0x04
#define HASWELL_DPCD_TRAINING_PREEMPHASIS_SHIFT	3
#define HASWELL_DPCD_TRAINING_PREEMPHASIS_MASK	0x18
#define HASWELL_DPCD_TRAINING_MAX_PREEMPHASIS	0x20

// Encode the source's DP_TRAINING_LANE*_SET byte. The max flags describe
// the source level being driven, not bits returned in ADJUST_REQUEST.
inline bool
haswell_dpcd_encode_lane_set(uint8 voltageSwing, uint8 preEmphasis,
	uint8* _laneSet)
{
	if (_laneSet == NULL || voltageSwing > 3 || preEmphasis > 3
		|| voltageSwing + preEmphasis > 3)
		return false;
	uint8 value = voltageSwing
		| (preEmphasis << HASWELL_DPCD_TRAINING_PREEMPHASIS_SHIFT);
	if (voltageSwing == 3)
		value |= HASWELL_DPCD_TRAINING_MAX_SWING;
	if (voltageSwing + preEmphasis == 3)
		value |= HASWELL_DPCD_TRAINING_MAX_PREEMPHASIS;
	*_laneSet = value;
	return true;
}


// Convert the sink's packed ADJUST_REQUEST_LANE0_1/LANE2_3 bytes into
// the consecutive TRAINING_LANE*_SET bytes. The caller supplies the two
// adjustment bytes in lane-pair order and must only publish output on success.
inline bool
haswell_dpcd_encode_lane_adjustments(const uint8* adjust, uint32 lanes,
	uint8* _laneSets)
{
	if (adjust == NULL || _laneSets == NULL
		|| (lanes != 1 && lanes != 2 && lanes != 4))
		return false;

	uint8 laneSets[4] = {0, 0, 0, 0};
	for (uint32 lane = 0; lane < lanes; lane++) {
		haswell_dp_lane_adjustment adjustment;
		if (!haswell_dpcd_lane_adjustment(adjust, lane, &adjustment)
			|| !haswell_dpcd_encode_lane_set(adjustment.voltageSwing,
				adjustment.preEmphasis, &laneSets[lane]))
			return false;
	}
	memcpy(_laneSets, laneSets, lanes);
	return true;
}




 
// Haswell DDI PHY translation entries. These are the HSW DP/eDP and FDI
// tables used by i915. Each entry is a pair of 32-bit DDI_BUF_TRANS words.
// DDI A-D use the DP/eDP table; DDI E is the FDI-only port on Haswell.

#define HASWELL_DP_TP_CTL_ENABLE			(1U << 31)
#define HASWELL_DP_TP_CTL_ENHANCED_FRAME	(1U << 18)
#define HASWELL_DP_TP_CTL_FDI_AUTOTRAIN	(1U << 15)
#define HASWELL_DP_TP_CTL_PATTERN_MASK		(7U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_1		(0U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_2		(1U << 8)
#define HASWELL_DP_TP_CTL_PATTERN_NORMAL	(3U << 8)
#define HASWELL_DP_TP_CTL_SCRAMBLE_DISABLE	(1U << 7)

inline bool
haswell_dp_tp_ctl_register_offset(uint32 portIndex, bool status,
	uint32* _offset)
{
	if (_offset == NULL || portIndex < 1 || portIndex > 5)
		return false;
	*_offset = 0x4040 + (portIndex - 1) * 0x100 + (status ? 4 : 0);
	return true;
}

inline bool
haswell_dp_tp_ctl_value(uint32 pattern, bool enhancedFraming,
	uint32* _value)
{
	if (_value == NULL || (pattern != HASWELL_DP_TP_CTL_PATTERN_1
		&& pattern != HASWELL_DP_TP_CTL_PATTERN_2
		&& pattern != HASWELL_DP_TP_CTL_PATTERN_3
		&& pattern != HASWELL_DP_TP_CTL_PATTERN_NORMAL))
		return false;
	*_value = HASWELL_DP_TP_CTL_ENABLE | pattern
		| (pattern == HASWELL_DP_TP_CTL_PATTERN_NORMAL ? 0
			: HASWELL_DP_TP_CTL_SCRAMBLE_DISABLE)
		| (enhancedFraming ? HASWELL_DP_TP_CTL_ENHANCED_FRAME : 0);
	return true;
}

struct haswell_ddi_translation {
	uint32 low;
	uint32 high;
};


inline bool
haswell_ddi_translation_register_offset(uint32 portIndex, uint32 entry,
	bool high, uint32* _offset)
{
	if (_offset == NULL || portIndex < 1 || portIndex > 5 || entry >= 9)
		return false;

	// Intel i915 _PORT() mapping: A=0x64e00, B=0x64e60, then
	// 0x60-byte per-port windows. Haiku's north pipe/port block starts
	// at 0x60000, so return the block-relative register offset.
	*_offset = 0x4e00 + (portIndex - 1) * 0x60 + entry * 8
		+ (high ? 4 : 0);
	return true;
}

inline bool
haswell_ddi_get_translation_table(uint32 portIndex,
	const haswell_ddi_translation** _entries, size_t* _count)
{
	static const haswell_ddi_translation dp[] = {
		{0x00ffffff, 0x0006000e},
		{0x00d75fff, 0x0005000a},
		{0x00c30fff, 0x00040006},
		{0x80aaafff, 0x000b0000},
		{0x00ffffff, 0x0005000a},
		{0x00d75fff, 0x000c0004},
		{0x80c30fff, 0x000b0000},
		{0x00ffffff, 0x00040006},
		{0x80d75fff, 0x000b0000}
	};
	static const haswell_ddi_translation fdi[] = {
		{0x00ffffff, 0x0007000e},
		{0x00d75fff, 0x000f000a},
		{0x00c30fff, 0x00060006},
		{0x00aaafff, 0x001e0000},
		{0x00ffffff, 0x000f000a},
		{0x00d75fff, 0x00160004},
		{0x00c30fff, 0x001e0000},
		{0x00ffffff, 0x00060006},
		{0x00d75fff, 0x001e0000}
	};

	if (_entries == NULL || _count == NULL)
		return false;
	*_entries = NULL;
	*_count = 0;

	// portIndex follows enum port_index: ANY=0, A=1 ... E=5.
	if (portIndex >= 1 && portIndex <= 4) {
		*_entries = dp;
		*_count = sizeof(dp) / sizeof(dp[0]);
		return true;
	}
	if (portIndex == 5) {
		*_entries = fdi;
		*_count = sizeof(fdi) / sizeof(fdi[0]);
		return true;
	}
	return false;
}

#endif // HASWELL_DDI_VALIDATION_H
