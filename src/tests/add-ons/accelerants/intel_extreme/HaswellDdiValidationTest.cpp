/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_ddi_validation.h"

#include <stdio.h>

static int sFailures = 0;

#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)

int
main()
{
	CHECK("four-lane HBR accepts 1080p60 RGB",
		haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 270000));
	CHECK("two-lane HBR accepts 1080p60 RGB",
		haswell_ddi_dp_bandwidth_is_valid(148500, 24, 2, 270000));
	CHECK("four-lane HBR accepts 4K30 RGB",
		haswell_ddi_dp_bandwidth_is_valid(297000, 24, 4, 270000));
	CHECK("four-lane HBR rejects 4K60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(594000, 24, 4, 270000));
	CHECK("two-lane HBR rejects 1440p60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(241500, 24, 2, 270000));
	CHECK("four-lane HBR rejects 4K30 10bpc RGB",
		!haswell_ddi_dp_bandwidth_is_valid(297000, 30, 4, 270000));
	CHECK("one-lane HBR rejects 1080p60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 1, 270000));
	CHECK("reject unsupported three-lane Haswell encoding",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 3, 270000));
	CHECK("reject zero pixel clock",
		!haswell_ddi_dp_bandwidth_is_valid(0, 24, 4, 270000));
	CHECK("reject zero color depth",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 0, 4, 270000));
	CHECK("reject zero link clock",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 0));
	CHECK("reject link clock outside supported validation range",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 810001));
	CHECK("reject nonstandard Haswell DP link rate",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 300000));


	// Live Haswell DDI clock-source decoding. The result is the effective
	// DisplayPort symbol clock (RBR=162 MHz, HBR=270 MHz, HBR2=540 MHz).
	uint32 linkClockKHz = 0;
	CHECK("LCPLL 810 selects RBR clock",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_LCPLL_810,
			HASWELL_DDI_LCPLL_LOCK, 0, 0, 0, &linkClockKHz)
		&& linkClockKHz == 162000);
	CHECK("LCPLL 1350 selects HBR clock",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350,
			HASWELL_DDI_LCPLL_LOCK, 0, 0, 0, &linkClockKHz)
		&& linkClockKHz == 270000);
	CHECK("LCPLL 2700 selects HBR2 clock",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_LCPLL_2700,
			HASWELL_DDI_LCPLL_LOCK, 0, 0, 0, &linkClockKHz)
		&& linkClockKHz == 540000);
	CHECK("reject unlocked LCPLL",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350,
			0, 0, 0, 0, &linkClockKHz));
	CHECK("SPLL 810 decodes RBR",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_SPLL,
			0, HASWELL_DDI_PLL_ENABLE | HASWELL_DDI_SPLL_FREQ_810,
			0, 0, &linkClockKHz) && linkClockKHz == 162000);
	CHECK("SPLL 1350 decodes HBR",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_SPLL,
			0, HASWELL_DDI_PLL_ENABLE | HASWELL_DDI_SPLL_FREQ_1350,
			0, 0, &linkClockKHz) && linkClockKHz == 270000);
	CHECK("SPLL 2700 decodes HBR2",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_SPLL,
			0, HASWELL_DDI_PLL_ENABLE | HASWELL_DDI_SPLL_FREQ_2700,
			0, 0, &linkClockKHz) && linkClockKHz == 540000);
	CHECK("reject disabled SPLL",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_SPLL,
			0, HASWELL_DDI_SPLL_FREQ_1350, 0, 0, &linkClockKHz));
	uint32 wrpllLCPLL = HASWELL_DDI_PLL_ENABLE
		| HASWELL_DDI_WRPLL_REF_LCPLL | 2 | (2 << 8) | (2 << 16);
	CHECK("WRPLL with LCPLL reference decodes HBR",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_WRPLL1,
			0, 0, wrpllLCPLL, 0, &linkClockKHz)
		&& linkClockKHz == 270000);
	uint32 wrpllSSC = HASWELL_DDI_PLL_ENABLE
		| HASWELL_DDI_WRPLL_REF_SSC | 2 | (2 << 8) | (40 << 16);
	CHECK("WRPLL with SSC reference decodes HBR",
		haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_WRPLL2,
			0, 0, 0, wrpllSSC, &linkClockKHz)
		&& linkClockKHz == 270000);
	CHECK("reject disabled WRPLL",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_WRPLL1,
			0, 0, wrpllLCPLL & ~HASWELL_DDI_PLL_ENABLE, 0, &linkClockKHz));
	CHECK("reject unknown port clock source",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_NONE,
			0, 0, 0, 0, &linkClockKHz));
	CHECK("reject zero WRPLL divider",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_WRPLL1,
			0, 0, HASWELL_DDI_PLL_ENABLE | HASWELL_DDI_WRPLL_REF_LCPLL
				| (2 << 8) | (2 << 16), 0, &linkClockKHz));
	CHECK("reject null link clock output",
		!haswell_ddi_link_clock_khz(HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350,
			HASWELL_DDI_LCPLL_LOCK, 0, 0, 0, NULL));
	CHECK("HBR2 bandwidth accepts 4K60 RGB",
		haswell_ddi_dp_bandwidth_is_valid(594000, 24, 4, 540000));
	CHECK("HBR2 bandwidth rejects 4K60 10bpc RGB",
		!haswell_ddi_dp_bandwidth_is_valid(594000, 30, 4, 540000));


	// Native DPCD receiver capability parsing and source/sink link selection.
	uint8 dpcdHbr2[] = {0x12, HASWELL_DPCD_LINK_RATE_HBR2,
		(uint8)(4 | HASWELL_DPCD_ENHANCED_FRAME_CAP)};
	haswell_dpcd_capabilities sink;
	uint8 dpcdHbr2Tps3[] = {0x12, HASWELL_DPCD_LINK_RATE_HBR2,
		(uint8)(4 | HASWELL_DPCD_ENHANCED_FRAME_CAP
			| HASWELL_DPCD_TPS3_SUPPORTED)};
	CHECK("parse TPS3 capability bit",
		haswell_dpcd_parse_capabilities(dpcdHbr2Tps3,
			sizeof(dpcdHbr2Tps3), &sink) && sink.tps3Supported);
	CHECK("parse DPCD 1.2 HBR2 four-lane capabilities",
		haswell_dpcd_parse_capabilities(dpcdHbr2, sizeof(dpcdHbr2), &sink)
		&& sink.revision == 0x12 && sink.maxLinkRate == HASWELL_DPCD_LINK_RATE_HBR2
		&& sink.maxLaneCount == 4 && sink.enhancedFraming);
	uint8 dpcdHbr[] = {0x11, HASWELL_DPCD_LINK_RATE_HBR, 2};
	CHECK("parse DPCD HBR two-lane capabilities",
		haswell_dpcd_parse_capabilities(dpcdHbr, sizeof(dpcdHbr), &sink)
		&& sink.maxLaneCount == 2 && !sink.enhancedFraming);
	CHECK("reject truncated DPCD capabilities",
		!haswell_dpcd_parse_capabilities(dpcdHbr, 2, &sink));
	uint8 dpcdUnknownRate[] = {0x12, 0x0c, 4};
	CHECK("reject unknown DPCD link-rate code",
		!haswell_dpcd_parse_capabilities(dpcdUnknownRate,
			sizeof(dpcdUnknownRate), &sink));
	uint8 dpcdInvalidLanes[] = {0x12, HASWELL_DPCD_LINK_RATE_HBR, 3};
	CHECK("reject invalid DPCD lane count",
		!haswell_dpcd_parse_capabilities(dpcdInvalidLanes,
			sizeof(dpcdInvalidLanes), &sink));
	CHECK("reject null DPCD capability output",
		!haswell_dpcd_parse_capabilities(dpcdHbr, sizeof(dpcdHbr), NULL));

	uint32 selectedRate = 0;
	uint32 selectedLanes = 0;
	CHECK("select HBR two-lane for 1080p60 with HBR2 source",
		haswell_dpcd_select_link(148500, 24,
			HASWELL_DPCD_LINK_RATE_HBR2, 4, sink,
			&selectedRate, &selectedLanes)
		&& selectedRate == 270000 && selectedLanes == 2);
	CHECK("do not exceed sink HBR capability",
		haswell_dpcd_select_link(165000, 24,
			HASWELL_DPCD_LINK_RATE_HBR2, 4, sink,
			&selectedRate, &selectedLanes)
		&& selectedRate == 270000 && selectedLanes == 2);
	CHECK("reject mode beyond sink HBR two-lane payload",
		!haswell_dpcd_select_link(594000, 24,
			HASWELL_DPCD_LINK_RATE_HBR2, 4, sink,
			&selectedRate, &selectedLanes));
	CHECK("reject invalid source lane count",
		!haswell_dpcd_select_link(148500, 24,
			HASWELL_DPCD_LINK_RATE_HBR2, 3, sink,
			&selectedRate, &selectedLanes));


	// DPCD training delay decoding follows DP 1.x interval rules.
	uint32 crDelay = 0;
	uint32 eqDelay = 0;
	CHECK("zero AUX interval uses 100us CR and 400us EQ delays",
		haswell_dpcd_training_delays(0x12, 0, &crDelay, &eqDelay)
		&& crDelay == 100 && eqDelay == 400);
	CHECK("DP 1.2 nonzero AUX interval uses 4ms units",
		haswell_dpcd_training_delays(0x12, 2, &crDelay, &eqDelay)
		&& crDelay == 8000 && eqDelay == 8000);
	CHECK("DP 1.4 keeps 100us CR delay with nonzero interval",
		haswell_dpcd_training_delays(0x14, 3, &crDelay, &eqDelay)
		&& crDelay == 100 && eqDelay == 12000);
	CHECK("reject out-of-range AUX interval",
		!haswell_dpcd_training_delays(0x12, 5, &crDelay, &eqDelay));
	CHECK("reject unsupported training-delay revision",
		!haswell_dpcd_training_delays(0x15, 0, &crDelay, &eqDelay));
	CHECK("reject null training-delay output",
		!haswell_dpcd_training_delays(0x12, 0, NULL, &eqDelay));


	// Select the legal sink/source channel-equalization pattern pair.
	uint8 sinkPattern = 0;
	uint32 sourcePattern = 0;
	CHECK("clock recovery always selects TPS1",
		haswell_dpcd_training_pattern(540000, true, true,
			&sinkPattern, &sourcePattern)
		&& sinkPattern == (HASWELL_DPCD_TRAINING_PATTERN_1
			| HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE)
		&& sourcePattern == HASWELL_DP_TP_CTL_PATTERN_1);
	CHECK("HBR2 selects TPS3 when sink advertises it",
		haswell_dpcd_training_pattern(540000, true, false,
			&sinkPattern, &sourcePattern)
		&& sinkPattern == (HASWELL_DPCD_TRAINING_PATTERN_3
			| HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE)
		&& sourcePattern == HASWELL_DP_TP_CTL_PATTERN_3);
	CHECK("HBR2 falls back to TPS2 without TPS3 capability",
		haswell_dpcd_training_pattern(540000, false, false,
			&sinkPattern, &sourcePattern)
		&& sinkPattern == (HASWELL_DPCD_TRAINING_PATTERN_2
			| HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE)
		&& sourcePattern == HASWELL_DP_TP_CTL_PATTERN_2);
	CHECK("RBR channel equalization uses TPS2",
		haswell_dpcd_training_pattern(162000, true, false,
			&sinkPattern, &sourcePattern)
		&& sinkPattern == (HASWELL_DPCD_TRAINING_PATTERN_2
			| HASWELL_DPCD_TRAINING_SCRAMBLING_DISABLE)
		&& sourcePattern == HASWELL_DP_TP_CTL_PATTERN_2);
	CHECK("reject unsupported link rate for training pattern",
		!haswell_dpcd_training_pattern(300000, false, false,
			&sinkPattern, &sourcePattern));
	CHECK("reject null training pattern output",
		!haswell_dpcd_training_pattern(270000, false, false,
			NULL, &sourcePattern));


	// Encode sink link configuration independently from source training.
	uint8 linkConfiguration[2] = {0, 0};
	CHECK("encode HBR2 four-lane enhanced-framing sink configuration",
		haswell_dpcd_link_configuration(540000, 4, true,
			linkConfiguration)
		&& linkConfiguration[0] == HASWELL_DPCD_LINK_RATE_HBR2
		&& linkConfiguration[1] == (4 | HASWELL_DPCD_ENHANCED_FRAME_ENABLE));
	CHECK("encode RBR one-lane sink configuration",
		haswell_dpcd_link_configuration(162000, 1, false,
			linkConfiguration)
		&& linkConfiguration[0] == HASWELL_DPCD_LINK_RATE_RBR
		&& linkConfiguration[1] == 1);
	CHECK("reject unsupported sink link clock",
		!haswell_dpcd_link_configuration(300000, 4, false,
			linkConfiguration));
	CHECK("reject unsupported sink lane count",
		!haswell_dpcd_link_configuration(270000, 3, false,
			linkConfiguration));
	CHECK("reject null sink link configuration",
		!haswell_dpcd_link_configuration(270000, 2, false, NULL));


	// DPCD training-status and per-lane adjustment parsing.
	uint8 crStatus[] = {0x11, 0x01};
	CHECK("clock recovery requires every active lane",
		haswell_dpcd_clock_recovery_done(crStatus, 2));
	CHECK("clock recovery fails if one lane is incomplete",
		!haswell_dpcd_clock_recovery_done(crStatus, 4));
	uint8 eqStatus[] = {0x77, 0x77};
	CHECK("channel equalization requires all lanes and interlane align",
		haswell_dpcd_channel_eq_done(eqStatus,
			HASWELL_DPCD_INTERLANE_ALIGN_DONE, 4));
	CHECK("channel equalization rejects missing interlane align",
		!haswell_dpcd_channel_eq_done(eqStatus, 0, 4));
	uint8 missingSymbolLock[] = {0x37, 0x77};
	CHECK("channel equalization rejects missing symbol lock",
		!haswell_dpcd_channel_eq_done(missingSymbolLock,
			HASWELL_DPCD_INTERLANE_ALIGN_DONE, 4));
	CHECK("reject invalid training lane count",
		!haswell_dpcd_clock_recovery_done(crStatus, 3));
	uint8 adjustBytes[] = { (uint8)(2 | (1 << 2) | (1 << 4)), 0 };
	haswell_dp_lane_adjustment adjustment;
	CHECK("decode lane zero voltage and pre-emphasis request",
		haswell_dpcd_lane_adjustment(adjustBytes, 0, &adjustment)
		&& adjustment.voltageSwing == 2 && adjustment.preEmphasis == 1);
	CHECK("decode lane one voltage request",
		haswell_dpcd_lane_adjustment(adjustBytes, 1, &adjustment)
		&& adjustment.voltageSwing == 1 && adjustment.preEmphasis == 0);
	uint8 invalidAdjust[] = { (uint8)(3 | (1 << 2)), 0 };
	CHECK("reject impossible combined voltage/pre-emphasis request",
		!haswell_dpcd_lane_adjustment(invalidAdjust, 0, &adjustment));
	CHECK("reject invalid lane adjustment index",
		!haswell_dpcd_lane_adjustment(adjustBytes, 4, &adjustment));


	uint8 laneSet = 0xff;
	CHECK("encode DP lane-set voltage and pre-emphasis",
		haswell_dpcd_encode_lane_set(2, 1, &laneSet)
		&& laneSet == (uint8)(2 | (1 << 3)));
	CHECK("set maximum swing and pre-emphasis flags at limits",
		haswell_dpcd_encode_lane_set(3, 0, &laneSet)
		&& laneSet == (uint8)(3 | HASWELL_DPCD_TRAINING_MAX_SWING
			| HASWELL_DPCD_TRAINING_MAX_PREEMPHASIS));
	CHECK("reject invalid DP lane-set level combination",
		!haswell_dpcd_encode_lane_set(2, 2, &laneSet));
	CHECK("reject null DP lane-set output",
		!haswell_dpcd_encode_lane_set(0, 0, NULL));


	uint8 encodedLaneSets[4] = {0xaa, 0xaa, 0xaa, 0xaa};
	uint8 laneAdjustments[] = {
		(uint8)(2 | (1 << 2)), (uint8)(1 | (2 << 2))
	};
	CHECK("encode two-lane sink adjustment requests",
		haswell_dpcd_encode_lane_adjustments(laneAdjustments, 2,
			encodedLaneSets)
		&& encodedLaneSets[0] == (uint8)(2 | (1 << 3))
		&& encodedLaneSets[1] == (uint8)(1 | (2 << 3))
		&& encodedLaneSets[2] == 0xaa);
	uint8 fourLaneAdjustments[] = {
		(uint8)(3 | (0 << 2) | (1 << 4)),
		(uint8)(0 | (3 << 2) | (2 << 4) | (1 << 6))
	};
	CHECK("encode four-lane requests with maximum-level flags",
		haswell_dpcd_encode_lane_adjustments(fourLaneAdjustments, 4,
			encodedLaneSets)
		&& encodedLaneSets[0] == (uint8)(3
			| HASWELL_DPCD_TRAINING_MAX_SWING
			| HASWELL_DPCD_TRAINING_MAX_PREEMPHASIS)
		&& encodedLaneSets[1] == (uint8)(1 | (3 << 3))
		&& encodedLaneSets[2] == (uint8)(2 | (1 << 3))
		&& encodedLaneSets[3] == (uint8)(1 | (2 << 3)));
	uint8 invalidLaneAdjustments[] = {(uint8)(3 | (1 << 2)), 0};
	encodedLaneSets[0] = 0xaa;
	CHECK("reject impossible adjustment without partially publishing lane set",
		!haswell_dpcd_encode_lane_adjustments(invalidLaneAdjustments, 2,
			encodedLaneSets) && encodedLaneSets[0] == 0xaa);
	CHECK("reject invalid lane count for adjustment encoding",
		!haswell_dpcd_encode_lane_adjustments(laneAdjustments, 3,
			encodedLaneSets));
	CHECK("reject null lane adjustment input",
		!haswell_dpcd_encode_lane_adjustments(NULL, 2, encodedLaneSets));


	// Haswell-specific DDI PHY tables: A-D are DP/eDP; E is FDI.
	const haswell_ddi_translation* translations = NULL;
	size_t translationCount = 0;
	CHECK("DDI A selects Haswell DP/eDP translation table",
		haswell_ddi_get_translation_table(1, &translations, &translationCount)
		&& translationCount == 9 && translations[0].low == 0x00ffffff
		&& translations[0].high == 0x0006000e);
	CHECK("DDI B selects Haswell DP translation table",
		haswell_ddi_get_translation_table(2, &translations, &translationCount)
		&& translationCount == 9 && translations[3].low == 0x80aaafff);
	CHECK("DDI D selects Haswell DP translation table",
		haswell_ddi_get_translation_table(4, &translations, &translationCount)
		&& translationCount == 9 && translations[8].high == 0x000b0000);
	CHECK("DDI E selects distinct Haswell FDI translation table",
		haswell_ddi_get_translation_table(5, &translations, &translationCount)
		&& translationCount == 9 && translations[0].high == 0x0007000e
		&& translations[3].high == 0x001e0000);
	CHECK("reject wildcard and non-Haswell DDI ports",
		!haswell_ddi_get_translation_table(0, &translations, &translationCount)
		&& !haswell_ddi_get_translation_table(6, &translations, &translationCount));
	CHECK("reject null translation table outputs",
		!haswell_ddi_get_translation_table(1, NULL, &translationCount)
		&& !haswell_ddi_get_translation_table(1, &translations, NULL));


	// Haswell DDI_BUF_TRANS register windows: encoded port index is
	// ANY=0, A=1 ... E=5. Verify both words and per-port stride.
	uint32 transOffset = 0;
	CHECK("DDI A translation low register offset",
		haswell_ddi_translation_register_offset(1, 0, false, &transOffset)
		&& transOffset == 0x4e00);
	CHECK("DDI A translation high register offset",
		haswell_ddi_translation_register_offset(1, 0, true, &transOffset)
		&& transOffset == 0x4e04);
	CHECK("DDI A final translation entry fits its window",
		haswell_ddi_translation_register_offset(1, 8, true, &transOffset)
		&& transOffset == 0x4e44);
	CHECK("DDI B translation window starts at documented offset",
		haswell_ddi_translation_register_offset(2, 0, false, &transOffset)
		&& transOffset == 0x4e60);
	CHECK("DDI C translation window uses 0x60-byte port stride",
		haswell_ddi_translation_register_offset(3, 0, false, &transOffset)
		&& transOffset == 0x4ec0);
	CHECK("DDI D translation window uses 0x60-byte port stride",
		haswell_ddi_translation_register_offset(4, 0, false, &transOffset)
		&& transOffset == 0x4f20);
	CHECK("DDI E translation window uses 0x60-byte port stride",
		haswell_ddi_translation_register_offset(5, 0, false, &transOffset)
		&& transOffset == 0x4f80);
	CHECK("reject invalid translation register coordinates",
		!haswell_ddi_translation_register_offset(0, 0, false, &transOffset)
		&& !haswell_ddi_translation_register_offset(6, 0, false, &transOffset)
		&& !haswell_ddi_translation_register_offset(1, 9, false, &transOffset)
		&& !haswell_ddi_translation_register_offset(1, 0, false, NULL));


	// Haswell DP_TP_CTL/STATUS are per-port registers at 0x64040/44,
	// with 0x100-byte port spacing.
	CHECK("DP_TP_CTL A offset",
		haswell_dp_tp_ctl_register_offset(1, false, &transOffset)
		&& transOffset == 0x4040);
	CHECK("DP_TP_STATUS A offset",
		haswell_dp_tp_ctl_register_offset(1, true, &transOffset)
		&& transOffset == 0x4044);
	CHECK("DP_TP_CTL B offset",
		haswell_dp_tp_ctl_register_offset(2, false, &transOffset)
		&& transOffset == 0x4140);
	CHECK("DP_TP_CTL E offset",
		haswell_dp_tp_ctl_register_offset(5, false, &transOffset)
		&& transOffset == 0x4440);
	CHECK("reject invalid DP training register port",
		!haswell_dp_tp_ctl_register_offset(0, false, &transOffset)
		&& !haswell_dp_tp_ctl_register_offset(6, true, &transOffset)
		&& !haswell_dp_tp_ctl_register_offset(1, false, NULL));

	uint32 trainingControl = 0;
	CHECK("build Haswell TP1 SST control word",
		haswell_dp_tp_ctl_value(HASWELL_DP_TP_CTL_PATTERN_1, false,
			&trainingControl)
		&& trainingControl == (HASWELL_DP_TP_CTL_ENABLE
			| HASWELL_DP_TP_CTL_SCRAMBLE_DISABLE));
	CHECK("build enhanced-framing TP2 control word",
		haswell_dp_tp_ctl_value(HASWELL_DP_TP_CTL_PATTERN_2, true,
			&trainingControl)
		&& trainingControl == (HASWELL_DP_TP_CTL_ENABLE
			| HASWELL_DP_TP_CTL_PATTERN_2
			| HASWELL_DP_TP_CTL_SCRAMBLE_DISABLE
			| HASWELL_DP_TP_CTL_ENHANCED_FRAME));
	CHECK("build Haswell TP3 SST control word",
		haswell_dp_tp_ctl_value(HASWELL_DP_TP_CTL_PATTERN_3, false,
			&trainingControl)
		&& trainingControl == (HASWELL_DP_TP_CTL_ENABLE
			| HASWELL_DP_TP_CTL_PATTERN_3
			| HASWELL_DP_TP_CTL_SCRAMBLE_DISABLE));
	CHECK("build normal SST control word",
		haswell_dp_tp_ctl_value(HASWELL_DP_TP_CTL_PATTERN_NORMAL, false,
			&trainingControl)
		&& trainingControl == (HASWELL_DP_TP_CTL_ENABLE
			| HASWELL_DP_TP_CTL_PATTERN_NORMAL));
	CHECK("reject unsupported training pattern",
		!haswell_dp_tp_ctl_value(2U << 8, false, &trainingControl)
		&& !haswell_dp_tp_ctl_value(HASWELL_DP_TP_CTL_PATTERN_1, false, NULL));

	if (sFailures != 0) {
		printf("%d Haswell DDI validation test(s) failed\n", sFailures);
		return 1;
	}
	printf("All Haswell DDI validation tests passed.\n");
	return 0;
}
