/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Intel backlight PWM period calculation regression tests.
 */

#include "intel_backlight_pwm.h"
#include "intel_vlv_cck_clock.h"
#include "intel_legacy_cdclk.h"
#include "intel_bxt_pll.h"
#include "intel_cursor_registers.h"
#include "intel_cursor_capabilities.h"
#include "intel_haswell_bcs.h"

#include <stdio.h>


static int32 sFailures = 0;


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
	/* Haswell BCS sync-flush register and sequence helpers. */
	CHECK("Haswell BCS sync flush sets masked Memory Sync and Sync Flush",
		intel_haswell_bcs_sync_flush_value() == 0x00600060);
	CHECK("Haswell BCS async sequence starts at one",
		intel_haswell_bcs_next_sequence(0) == 1);
	CHECK("Haswell BCS async sequence skips reserved zero on wrap",
		intel_haswell_bcs_next_sequence(0xffffffff) == 1);
	CHECK("Haswell BCS completion accepts exact sequence",
		intel_haswell_bcs_sequence_reached(42, 42));
	CHECK("Haswell BCS completion accepts later sequence",
		intel_haswell_bcs_sequence_reached(43, 42));
	CHECK("Haswell BCS completion rejects earlier sequence",
		!intel_haswell_bcs_sequence_reached(41, 42));
	CHECK("Haswell BCS completion comparison handles wrap",
		intel_haswell_bcs_sequence_reached(1, 0xffffffff));

	/* Backlight hook eligibility: fail closed on incomplete VBT data. */
	CHECK("backlight rejects missing VBT",
		!intel_backlight_control_is_eligible(false, true, 20000, true,
			0, false, true, false, false));
	CHECK("backlight rejects invalid PWM configuration",
		!intel_backlight_control_is_eligible(true, false, 20000, true,
			0, false, true, false, false));
	CHECK("backlight rejects zero PWM frequency",
		!intel_backlight_control_is_eligible(true, true, 0, true,
			0, false, true, false, false));
	CHECK("backlight rejects unsupported control method",
		!intel_backlight_control_is_eligible(true, true, 20000, false,
			0, false, true, false, false));
	CHECK("legacy LVDS accepts valid primary-controller metadata",
		intel_backlight_control_is_eligible(true, true, 20000, true,
			0, false, true, false, false));
	CHECK("legacy LVDS rejects secondary controller",
		!intel_backlight_control_is_eligible(true, true, 20000, true,
			1, true, true, false, false));
	CHECK("DDI/eDP accepts valid internal DisplayPort route",
		intel_backlight_control_is_eligible(true, true, 20000, true,
			0, false, false, true, true));
	CHECK("DDI/eDP rejects external-only DisplayPort",
		!intel_backlight_control_is_eligible(true, true, 20000, true,
			0, false, false, true, false));
	CHECK("DDI/eDP rejects non-DDI platform",
		!intel_backlight_control_is_eligible(true, true, 20000, true,
			0, false, false, false, true));
	CHECK("APL accepts valid secondary PWM controller",
		intel_backlight_control_is_eligible(true, true, 20000, true,
			1, true, false, true, true));
	CHECK("non-APL rejects secondary PWM controller",
		!intel_backlight_control_is_eligible(true, true, 20000, true,
			1, false, false, true, true));
	CHECK("all platforms reject out-of-range PWM controller",
		!intel_backlight_control_is_eligible(true, true, 20000, true,
			2, true, false, true, true));

	intel_legacy_cursor_capabilities i845CursorCapabilities;
	CHECK("i845 cursor capabilities expose independent dimensions",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I845_I865, false,
			i845CursorCapabilities)
			&& i845CursorCapabilities.hasIndependentHeight
			&& i845CursorCapabilities.hasStrideField);
	CHECK("i845 cursor accepts non-power-of-two visible width with padded stride",
		intel_legacy_cursor_dimensions_valid(i845CursorCapabilities, 65, 37)
			&& intel_legacy_cursor_stride_valid(i845CursorCapabilities,
				65, 512));
	CHECK("i845 cursor accepts 100-pixel width with 512-byte stride",
		intel_legacy_cursor_stride_valid(i845CursorCapabilities, 100, 512));
	CHECK("i845 cursor accepts 256-pixel width with 1024-byte stride",
		intel_legacy_cursor_stride_valid(i845CursorCapabilities, 256, 1024));
	CHECK("i845 cursor accepts maximum 512-pixel width and stride",
		intel_legacy_cursor_dimensions_valid(i845CursorCapabilities, 512, 1023)
			&& intel_legacy_cursor_stride_valid(i845CursorCapabilities,
				512, 2048));
	CHECK("i845 cursor rejects stride smaller than padded row width",
		!intel_legacy_cursor_stride_valid(i845CursorCapabilities, 65, 256));
	CHECK("i845 cursor rejects mismatched oversized stride",
		!intel_legacy_cursor_stride_valid(i845CursorCapabilities, 65, 1024));
	CHECK("i845 cursor rejects width beyond hardware maximum",
		!intel_legacy_cursor_dimensions_valid(i845CursorCapabilities, 513, 32));
	uint32 i845CursorSize = 0;
	uint32 i845CursorControl = 0;
	CHECK("i845 cursor size encodes independent width and height",
		intel_i845_cursor_encode_size(65, 37, i845CursorSize)
			&& i845CursorSize == ((37 << 12) | 65));
	CHECK("i845 cursor control selects padded 512-byte stride",
		intel_i845_cursor_encode_control(65, 512, i845CursorControl)
			&& (i845CursorControl & (3UL << 28)) == (1UL << 28));
	CHECK("i845 cursor control rejects an incorrect stride encoding",
		!intel_i845_cursor_encode_control(65, 256, i845CursorControl));
	CHECK("i845 cursor size rejects zero dimensions",
		!intel_i845_cursor_encode_size(0, 37, i845CursorSize)
			&& !intel_i845_cursor_encode_size(65, 0, i845CursorSize));

	intel_cursor_register_set cursorRegisters;
	CHECK("845/865 cursor has legacy size register and physical addressing",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_I845_865,
			INTEL_CURSOR_PIPE_ID_A, cursorRegisters)
			&& cursorRegisters.control == 0x70080
			&& cursorRegisters.base == 0x70084
			&& cursorRegisters.position == 0x70088
			&& cursorRegisters.sizeOrFbc == 0x700a0
			&& cursorRegisters.hasSize
			&& !cursorRegisters.hasFbcControl
			&& cursorRegisters.requiresPhysicalAddress);
	CHECK("845/865 cursor rejects nonexistent B cursor instance",
		!intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_I845_865,
			INTEL_CURSOR_PIPE_ID_B, cursorRegisters));
	CHECK("i9xx cursor B uses the legacy B register block",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_I9XX,
			INTEL_CURSOR_PIPE_ID_B, cursorRegisters)
			&& cursorRegisters.control == 0x700c0
			&& !cursorRegisters.hasSize
			&& !cursorRegisters.hasFbcControl
			&& cursorRegisters.sizeOrFbc == 0
			&& cursorRegisters.live == 0);
	CHECK("G4x exposes cursor live-surface status",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_G4X,
			INTEL_CURSOR_PIPE_ID_A, cursorRegisters)
			&& cursorRegisters.live == 0x700ac
			&& cursorRegisters.hasLiveSurface);
	CHECK("Ivy Bridge cursor B uses its relocated register block",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_IVB,
			INTEL_CURSOR_PIPE_ID_B, cursorRegisters)
			&& cursorRegisters.control == 0x71080
			&& cursorRegisters.sizeOrFbc == 0x710a0
			&& cursorRegisters.hasFbcControl
			&& cursorRegisters.hasLiveSurface);
	CHECK("Ivy Bridge layout rejects D cursor instance",
		!intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_IVB,
			INTEL_CURSOR_PIPE_ID_D, cursorRegisters));
	CHECK("Cherryview cursor C uses its distinct register block",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_CHV,
			INTEL_CURSOR_PIPE_ID_C, cursorRegisters)
			&& cursorRegisters.control == 0x700e0
			&& cursorRegisters.hasFbcControl);
	CHECK("Tiger Lake layout exposes cursor D",
		intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_TGL,
			INTEL_CURSOR_PIPE_ID_D, cursorRegisters)
			&& cursorRegisters.control == 0x73080
			&& cursorRegisters.hasFbcControl
			&& cursorRegisters.hasLiveSurface);
	CHECK("Tiger Lake layout rejects invalid pipe",
		!intel_cursor_register_set_for_layout(INTEL_CURSOR_LAYOUT_TGL,
			(enum intel_cursor_pipe_id)4, cursorRegisters));

	intel_legacy_cursor_capabilities legacyCursorCaps;
	CHECK("i830 cursor requires 16 KiB physical alignment",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I830, false, legacyCursorCaps)
			&& legacyCursorCaps.minimumPhysicalAlignment == 16384
			&& legacyCursorCaps.requiresPipeSelect
			&& !legacyCursorCaps.usesPipeLocalRegisters);
	CHECK("i85x cursor requires 256-byte physical alignment",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I85X, false, legacyCursorCaps)
			&& legacyCursorCaps.minimumPhysicalAlignment == 256);
	CHECK("i915/i945 cursor uses 4 KiB physical alignment",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I915_I945, false, legacyCursorCaps)
			&& legacyCursorCaps.minimumPhysicalAlignment == 4096);
	CHECK("i915/i945 VT-d workaround raises alignment to 64 KiB",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I915_I945, true, legacyCursorCaps)
			&& legacyCursorCaps.minimumPhysicalAlignment == 65536);
	CHECK("i845/i865 cursor uses 32-byte alignment and stride field",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I845_I865, false, legacyCursorCaps)
			&& legacyCursorCaps.minimumPhysicalAlignment == 32
			&& legacyCursorCaps.hasStrideField
			&& legacyCursorCaps.hasIndependentHeight);
	CHECK("i845 cursor accepts 64-pixel width and 256-byte stride",
		intel_legacy_cursor_dimensions_valid(legacyCursorCaps, 64, 37)
			&& intel_legacy_cursor_stride_valid(legacyCursorCaps, 64, 256));
	CHECK("i845 cursor rejects width not aligned to 64 pixels",
		!intel_legacy_cursor_dimensions_valid(legacyCursorCaps, 65, 37));
	CHECK("i845 cursor rejects unsupported stride",
		!intel_legacy_cursor_stride_valid(legacyCursorCaps, 64, 768));
	CHECK("i845 cursor rejects stride smaller than pixel row",
		!intel_legacy_cursor_stride_valid(legacyCursorCaps, 128, 256));
	CHECK("i9xx cursor requires square 64/128/256 dimensions",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_I915_I945, false, legacyCursorCaps)
			&& intel_legacy_cursor_dimensions_valid(legacyCursorCaps, 128, 128)
			&& !intel_legacy_cursor_dimensions_valid(legacyCursorCaps, 128, 64)
			&& !intel_legacy_cursor_dimensions_valid(legacyCursorCaps, 96, 96));
	CHECK("i9xx cursor stride is width times four",
		intel_legacy_cursor_stride_valid(legacyCursorCaps, 128, 512)
			&& !intel_legacy_cursor_stride_valid(legacyCursorCaps, 128, 1024));
	CHECK("G4x cursor uses pipe-local registers",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_G4X, false, legacyCursorCaps)
			&& legacyCursorCaps.usesPipeLocalRegisters
			&& !legacyCursorCaps.requiresPipeSelect);
	CHECK("Gen5 cursor uses pipe-local registers without trickle workaround",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_GEN5, false, legacyCursorCaps)
			&& legacyCursorCaps.usesPipeLocalRegisters
			&& !legacyCursorCaps.requiresTrickleFeedDisable);
	CHECK("Gen6 cursor requires the trickle-feed workaround",
		intel_legacy_cursor_capabilities_for_platform(
			INTEL_CURSOR_PLATFORM_GEN6, false, legacyCursorCaps)
			&& legacyCursorCaps.usesPipeLocalRegisters
			&& legacyCursorCaps.requiresTrickleFeedDisable);
	CHECK("cursor capability decoder rejects unknown platform",
		!intel_legacy_cursor_capabilities_for_platform(
			(enum intel_legacy_cursor_platform)99, false, legacyCursorCaps));

	uint32 i845CursorSize = 0;
	CHECK("i845 cursor size encodes independent width and height",
		intel_i845_cursor_encode_size(64, 37, i845CursorSize)
			&& i845CursorSize == ((37UL << 12) | 64));
	CHECK("i845 cursor size rejects non-64-pixel width",
		!intel_i845_cursor_encode_size(65, 37, i845CursorSize));
	CHECK("i845 cursor size rejects height beyond register field",
		!intel_i845_cursor_encode_size(64, 1024, i845CursorSize));
	CHECK("i845 cursor size rejects width beyond maximum stride",
		!intel_i845_cursor_encode_size(576, 37, i845CursorSize));
	uint32 i845CursorControl = 0;
	CHECK("i845 cursor control encodes ARGB and 256-byte stride",
		intel_i845_cursor_encode_control(64, 256, i845CursorControl)
			&& i845CursorControl == 0x84000000);
	CHECK("i845 cursor control encodes 512-byte stride",
		intel_i845_cursor_encode_control(128, 512, i845CursorControl)
			&& i845CursorControl == 0x94000000);
	CHECK("i845 cursor control rejects undersized stride",
		!intel_i845_cursor_encode_control(128, 256, i845CursorControl));

	uint32 cursorControl = 0;
	CHECK("i9xx cursor encodes 64-pixel ARGB mode",
		intel_i9xx_cursor_control_for_size(64, 0, false, cursorControl)
			&& cursorControl == INTEL_I9XX_CURSOR_MODE_64_ARGB_AX);
	CHECK("i9xx cursor encodes 128-pixel ARGB mode",
		intel_i9xx_cursor_control_for_size(128, 0, false, cursorControl)
			&& cursorControl == INTEL_I9XX_CURSOR_MODE_128_ARGB_AX);
	CHECK("i9xx cursor encodes 256-pixel ARGB mode",
		intel_i9xx_cursor_control_for_size(256, 0, false, cursorControl)
			&& cursorControl == INTEL_I9XX_CURSOR_MODE_256_ARGB_AX);
	CHECK("i9xx cursor pipe-select encoding selects pipe B",
		intel_i9xx_cursor_control_for_size(64, 1, true, cursorControl)
			&& cursorControl == (INTEL_I9XX_CURSOR_MODE_64_ARGB_AX
				| (1UL << 28)));
	CHECK("i9xx cursor pipe-select rejects pipe ordinal outside A-C",
		!intel_i9xx_cursor_control_for_size(64, 3, true, cursorControl));
	CHECK("i9xx cursor mode encoder rejects unsupported size",
		!intel_i9xx_cursor_control_for_size(96, 0, false, cursorControl));
	uint32 cursorPosition = 0;
	CHECK("i9xx cursor position encodes positive coordinates",
		intel_i9xx_cursor_encode_position(123, 456, cursorPosition)
			&& cursorPosition == (123UL | (456UL << 16)));
	CHECK("i9xx cursor position encodes negative X and Y",
		intel_i9xx_cursor_encode_position(-123, -456, cursorPosition)
			&& cursorPosition == (INTEL_I9XX_CURSOR_X_SIGN | 123UL
				| INTEL_I9XX_CURSOR_Y_SIGN | (456UL << 16)));
	CHECK("i9xx cursor position rejects unrepresentable coordinates",
		!intel_i9xx_cursor_encode_position(32768, 0, cursorPosition));

	uint32 period = 0;
	uint32 hrawClock = 0;
	uint32 cdclkKHz = 0;

	intel_bxt_dp_pll_parameters bxtPll;
	CHECK("BXT DP 1.62 GHz link rate selects a 6.48 GHz VCO",
		intel_bxt_dp_pll_parameters_for_link_rate(162000, &bxtPll)
			&& bxtPll.p1 == 4 && bxtPll.p2 == 2
			&& bxtPll.vco_khz == 6480000
			&& bxtPll.m2_fraction_enabled);
	CHECK("BXT DP 2.70 GHz link rate selects the 5.40 GHz VCO",
		intel_bxt_dp_pll_parameters_for_link_rate(270000, &bxtPll)
			&& bxtPll.p1 == 4 && bxtPll.p2 == 1
			&& bxtPll.vco_khz == 5400000
			&& bxtPll.proportional_coefficient == 3
			&& bxtPll.integral_coefficient == 8);
	CHECK("BXT DP 5.40 GHz link rate uses the divide-by-two preset",
		intel_bxt_dp_pll_parameters_for_link_rate(540000, &bxtPll)
			&& bxtPll.p1 == 2 && bxtPll.p2 == 1
			&& bxtPll.vco_khz == 5400000);
	CHECK("BXT DP 2.16 GHz link rate selects its fractional preset",
		intel_bxt_dp_pll_parameters_for_link_rate(216000, &bxtPll)
			&& bxtPll.p1 == 3 && bxtPll.p2 == 2
			&& bxtPll.m2_fraction == 1677722);
	CHECK("BXT DP 2.43 GHz link rate selects its fractional preset",
		intel_bxt_dp_pll_parameters_for_link_rate(243000, &bxtPll)
			&& bxtPll.p1 == 4 && bxtPll.p2 == 1
			&& bxtPll.vco_khz == 4860000
			&& bxtPll.m2_fraction == 1258291);
	CHECK("BXT DP 3.24 GHz link rate selects its fractional preset",
		intel_bxt_dp_pll_parameters_for_link_rate(324000, &bxtPll)
			&& bxtPll.p1 == 4 && bxtPll.p2 == 1
			&& bxtPll.vco_khz == 6480000);
	CHECK("BXT DP 4.32 GHz link rate selects its fractional preset",
		intel_bxt_dp_pll_parameters_for_link_rate(432000, &bxtPll)
			&& bxtPll.p1 == 3 && bxtPll.p2 == 1
			&& bxtPll.vco_khz == 6480000);
	CHECK("BXT rejects an unsupported DP link rate",
		!intel_bxt_dp_pll_parameters_for_link_rate(123456, &bxtPll));
	CHECK("BXT rejects a null PLL parameter result",
		!intel_bxt_dp_pll_parameters_for_link_rate(162000, NULL));

	CHECK("BXT DP preset validates all derived fields",
		intel_bxt_dp_pll_parameters_for_link_rate(162000, &bxtPll)
			&& intel_bxt_dp_pll_parameters_are_valid(162000, &bxtPll));
	CHECK("BXT DP preset validator rejects a mismatched VCO",
		(bxtPll.vco_khz++, 
			!intel_bxt_dp_pll_parameters_are_valid(162000, &bxtPll)));
	CHECK("BXT DP preset validator rejects a fractional-enable mismatch",
		(intel_bxt_dp_pll_parameters_for_link_rate(162000, &bxtPll),
			bxtPll.m2_fraction_enabled = false,
			!intel_bxt_dp_pll_parameters_are_valid(162000, &bxtPll)));
	CHECK("BXT DP preset validator rejects a wrong lane-stagger value",
		(intel_bxt_dp_pll_parameters_for_link_rate(270000, &bxtPll),
			bxtPll.lane_stagger = 0x18,
			!intel_bxt_dp_pll_parameters_are_valid(270000, &bxtPll)));
	CHECK("BXT DP preset validator rejects a null parameter record",
		!intel_bxt_dp_pll_parameters_are_valid(162000, NULL));
	intel_bxt_hdmi_pll_parameters bxtHdmiPll;
	CHECK("BXT HDMI 148.5 MHz selects a valid fractional PLL",
		intel_bxt_hdmi_pll_parameters_for_dot_clock(148500, &bxtHdmiPll)
			&& bxtHdmiPll.p1 == 3 && bxtHdmiPll.p2 == 3
			&& bxtHdmiPll.m1 == 2 && bxtHdmiPll.n == 1
			&& bxtHdmiPll.vco_khz == 6682500
			&& bxtHdmiPll.dot_khz == 148500);
	CHECK("BXT HDMI 25.175 MHz computes the fractional clock exactly",
		intel_bxt_hdmi_pll_parameters_for_dot_clock(25175, &bxtHdmiPll)
			&& bxtHdmiPll.p1 == 4 && bxtHdmiPll.p2 == 12
			&& bxtHdmiPll.vco_khz == 6042000
			&& bxtHdmiPll.dot_khz == 25175
			&& bxtHdmiPll.error_ppm == 0);
	CHECK("BXT HDMI 594 MHz selects the maximum supported dot clock",
		intel_bxt_hdmi_pll_parameters_for_dot_clock(594000, &bxtHdmiPll)
			&& bxtHdmiPll.p1 == 2 && bxtHdmiPll.p2 == 1
			&& bxtHdmiPll.dot_khz == 594000);
	CHECK("BXT HDMI rejects dot clocks below the hardware search range",
		!intel_bxt_hdmi_pll_parameters_for_dot_clock(24999, &bxtHdmiPll));
	CHECK("BXT HDMI rejects dot clocks above the hardware search range",
		!intel_bxt_hdmi_pll_parameters_for_dot_clock(594001, &bxtHdmiPll));
	CHECK("BXT HDMI rejects a null PLL parameter result",
		!intel_bxt_hdmi_pll_parameters_for_dot_clock(148500, NULL));
	intel_bxt_port_pll_configuration bxtPortPll;
	CHECK("BXT port PLL builds a DP configuration for port A",
		intel_bxt_port_pll_configuration_for_dp(1, 162000, &bxtPortPll)
			&& bxtPortPll.port == 1
			&& bxtPortPll.protocol == INTEL_BXT_PORT_PLL_DP
			&& intel_bxt_port_pll_configuration_is_valid(&bxtPortPll));
	CHECK("BXT port PLL builds an HDMI configuration for port C",
		intel_bxt_port_pll_configuration_for_hdmi(3, 148500, &bxtPortPll)
			&& bxtPortPll.port == 3
			&& bxtPortPll.protocol == INTEL_BXT_PORT_PLL_HDMI
			&& intel_bxt_port_pll_configuration_is_valid(&bxtPortPll));
	CHECK("BXT port PLL rejects a port without a dedicated PLL",
		!intel_bxt_port_pll_configuration_for_dp(4, 162000, &bxtPortPll));
	CHECK("BXT port PLL rejects unsupported DP link rates",
		!intel_bxt_port_pll_configuration_for_dp(1, 123456, &bxtPortPll));
	CHECK("BXT port PLL rejects null configuration output",
		!intel_bxt_port_pll_configuration_for_hdmi(1, 148500, NULL));
	CHECK("BXT port PLL validator rejects unsupported odd HDMI divider",
		(intel_bxt_port_pll_configuration_for_hdmi(2, 148500, &bxtPortPll),
			bxtPortPll.hdmi.p2 = 11,
			!intel_bxt_port_pll_configuration_is_valid(&bxtPortPll)));
	CHECK("BXT port PLL validator rejects a mismatched HDMI error value",
		(intel_bxt_port_pll_configuration_for_hdmi(2, 148500, &bxtPortPll),
			bxtPortPll.hdmi.error_ppm++,
			!intel_bxt_port_pll_configuration_is_valid(&bxtPortPll)));
	CHECK("BXT port PLL validator rejects HDMI VCO corruption",
		(intel_bxt_port_pll_configuration_for_hdmi(2, 148500, &bxtPortPll),
			bxtPortPll.hdmi.vco_khz++,
			!intel_bxt_port_pll_configuration_is_valid(&bxtPortPll)));
	CHECK("BXT port PLL failure preserves the previous configuration",
		(intel_bxt_port_pll_configuration_for_hdmi(3, 148500, &bxtPortPll),
			bxtPortPll.port = 2,
			!intel_bxt_port_pll_configuration_for_dp(4, 162000,
				&bxtPortPll)
				&& bxtPortPll.port == 2
				&& bxtPortPll.protocol == INTEL_BXT_PORT_PLL_HDMI));
	CHECK("BXT HDMI failure preserves the caller's previous result",
		(bxtHdmiPll.dot_khz = 1234,
			!intel_bxt_hdmi_pll_parameters_for_dot_clock(24999, &bxtHdmiPll)
				&& bxtHdmiPll.dot_khz == 1234));
	CHECK("BXT DP preset validator rejects an out-of-range p2 divider",
		(intel_bxt_dp_pll_parameters_for_link_rate(162000, &bxtPll),
			bxtPll.p2 = 3,
			!intel_bxt_dp_pll_parameters_are_valid(162000, &bxtPll)));
	CHECK("BXT DP preset validator rejects a huge link rate without VCO wrap",
		(intel_bxt_dp_pll_parameters_for_link_rate(162000, &bxtPll),
			!intel_bxt_dp_pll_parameters_are_valid(0xffffffffUL, &bxtPll)));

	CHECK("active-high PWM preserves logical duty",
		intel_backlight_pwm_duty(25, 100, false) == 25);
	CHECK("active-low PWM inverts logical duty",
		intel_backlight_pwm_duty(25, 100, true) == 75);
	CHECK("active-low PWM maps zero logical brightness to full compare",
		intel_backlight_pwm_duty(0, 100, true) == 100);
	CHECK("active-low PWM maps full logical brightness to zero compare",
		intel_backlight_pwm_duty(100, 100, true) == 0);
	CHECK("PWM duty conversion clamps out-of-range logical duty",
		intel_backlight_pwm_duty(101, 100, false) == 100);
	CHECK("active-low PWM read conversion restores logical duty",
		intel_backlight_pwm_logical_duty(75, 100, true) == 25);
	CHECK("active-high PWM read conversion preserves duty",
		intel_backlight_pwm_logical_duty(25, 100, false) == 25);
	CHECK("PWM read conversion clamps stale hardware duty",
		intel_backlight_pwm_logical_duty(101, 100, true) == 0);

	CHECK("Gen4/VLV polarity bit 28 decodes active-low",
		intel_backlight_pwm_active_low(1UL << 28, 1UL << 28));
	CHECK("Pineview polarity bit 0 decodes active-low",
		intel_backlight_pwm_active_low(1UL, 1UL));
	CHECK("PCH/BXT polarity bit 29 decodes active-low",
		intel_backlight_pwm_active_low(1UL << 29, 1UL << 29));
	CHECK("clear platform polarity bit decodes active-high",
		!intel_backlight_pwm_active_low(0, 1UL << 29));

	uint32 selectedPipe = 99;
	CHECK("VLV selects pipe A when only A PWM is enabled",
		intel_backlight_select_enabled_pipe(true, false, &selectedPipe)
			&& selectedPipe == 0);
	CHECK("VLV selects pipe B when only B PWM is enabled",
		intel_backlight_select_enabled_pipe(false, true, &selectedPipe)
			&& selectedPipe == 1);
	CHECK("VLV rejects ambiguous dual-enabled PWM controllers",
		(selectedPipe = 99,
			!intel_backlight_select_enabled_pipe(true, true, &selectedPipe)
				&& selectedPipe == 99));
	CHECK("VLV rejects disabled PWM controllers",
		(selectedPipe = 99,
			!intel_backlight_select_enabled_pipe(false, false, &selectedPipe)
				&& selectedPipe == 99));
	CHECK("VLV pipe selection rejects null output",
		!intel_backlight_select_enabled_pipe(true, false, NULL));

	CHECK("BXT utility pin accepts enabled PWM on pipe A",
		intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE | INTEL_BXT_UTIL_PIN_MODE_PWM));
	CHECK("BXT utility pin accepts enabled PWM on pipe B",
		intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE | INTEL_BXT_UTIL_PIN_MODE_PWM
				| (1UL << 29)));
	CHECK("BXT utility pin polarity does not alter PWM route validation",
		intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE | INTEL_BXT_UTIL_PIN_MODE_PWM
				| (1UL << 22)));
	CHECK("BXT utility pin accepts enabled PWM on pipe C",
		intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE | INTEL_BXT_UTIL_PIN_MODE_PWM
				| (2UL << 29)));
	CHECK("BXT utility pin rejects a disabled route",
		!intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_MODE_PWM));
	CHECK("BXT utility pin rejects a non-PWM mode",
		!intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE));
	CHECK("BXT utility pin rejects reserved pipe selector three",
		!intel_bxt_util_pin_pwm_route_valid(
			INTEL_BXT_UTIL_PIN_ENABLE | INTEL_BXT_UTIL_PIN_MODE_PWM
				| (3UL << 29)));

	uint32 legacyCdclk = 0;
	CHECK("i85x HPLLCC selector zero selects 200 MHz",
		intel_i85x_cdclk(0, 2, &legacyCdclk) && legacyCdclk == 200000);
	CHECK("i85x HPLLCC selector two selects 133.333 MHz",
		intel_i85x_cdclk(2, 2, &legacyCdclk) && legacyCdclk == 133333);
	CHECK("i85x HPLLCC selector three selects 266.667 MHz",
		intel_i85x_cdclk(3, 2, &legacyCdclk) && legacyCdclk == 266667);
	CHECK("i85x HPLLCC selector seven selects 250 MHz",
		intel_i85x_cdclk(7, 2, &legacyCdclk) && legacyCdclk == 250000);
	CHECK("852GM revision one forces 133.333 MHz",
		intel_i85x_cdclk(0xffff, 1, &legacyCdclk)
			&& legacyCdclk == 133333);
	CHECK("i85x rejects failed HPLLCC read",
		!intel_i85x_cdclk(0xffff, 2, &legacyCdclk));
	uint32 i865Clock = 0;
	CHECK("i865G uses fixed 266.667 MHz display clock",
		intel_i865_cdclk(&i865Clock) && i865Clock == 266667);
	CHECK("i865G clock decoder rejects null output",
		!intel_i865_cdclk(NULL));
	CHECK("i845G uses fixed 200 MHz display clock",
		intel_i845_cdclk(&legacyCdclk) && legacyCdclk == 200000);
	CHECK("i965G uses fixed 400 MHz display clock",
		intel_i965g_cdclk(&legacyCdclk) && legacyCdclk == 400000);
	CHECK("fixed legacy clock decoders reject null output",
		!intel_i845_cdclk(NULL) && !intel_i965g_cdclk(NULL));
	uint32 legacyVco = 0;
	CHECK("G45 HPLL selector three is 4.8 GHz",
		intel_legacy_hpll_vco(3, INTEL_LEGACY_HPLL_G45, &legacyVco)
			&& legacyVco == 4800000);
	CHECK("G45 rejects reserved HPLL selector",
		!intel_legacy_hpll_vco(4, INTEL_LEGACY_HPLL_G45, &legacyVco));
	CHECK("i965GM HPLL selector zero is 3.2 GHz",
		intel_legacy_hpll_vco(0, INTEL_LEGACY_HPLL_I965GM, &legacyVco)
			&& legacyVco == 3200000);
	CHECK("i965GM HPLL selector six is 4.266667 GHz",
		intel_legacy_hpll_vco(6, INTEL_LEGACY_HPLL_I965GM, &legacyVco)
			&& legacyVco == 4266667);
	CHECK("G33 HPLL selector four is 6.4 GHz",
		intel_legacy_hpll_vco(4, INTEL_LEGACY_HPLL_G33, &legacyVco)
			&& legacyVco == 6400000);
	CHECK("GM45 HPLL selector four is 2.666667 GHz",
		intel_legacy_hpll_vco(4, INTEL_LEGACY_HPLL_GM45, &legacyVco)
			&& legacyVco == 2666667);
	CHECK("legacy HPLL rejects reserved selector",
		!intel_legacy_hpll_vco(7, INTEL_LEGACY_HPLL_G33, &legacyVco));
	CHECK("legacy HPLL rejects out-of-range selector",
		!intel_legacy_hpll_vco(8, INTEL_LEGACY_HPLL_GM45, &legacyVco));
	CHECK("legacy HPLL rejects null output",
		!intel_legacy_hpll_vco(0, INTEL_LEGACY_HPLL_G33, NULL));

	CHECK("i830 uses fixed 133.333 MHz display clock",
		intel_i830_cdclk(&legacyCdclk) && legacyCdclk == 133333);
	CHECK("i965GM decodes 3.2 GHz HPLL with divisor 16",
		intel_i965gm_cdclk(3200000, 1 << 8, &legacyCdclk)
			&& legacyCdclk == 200000);
	CHECK("i965GM decodes 4 GHz HPLL with divisor 12",
		intel_i965gm_cdclk(4000000, 2 << 8, &legacyCdclk)
			&& legacyCdclk == 333333);
	CHECK("i965GM rejects an invalid divisor selector",
		!intel_i965gm_cdclk(3200000, 0, &legacyCdclk));
	CHECK("i965GM rejects an unsupported HPLL VCO",
		!intel_i965gm_cdclk(4800000, 1 << 8, &legacyCdclk));
	CHECK("G33 decodes 3.2 GHz HPLL selector zero",
		intel_g33_cdclk(3200000, 0, &legacyCdclk)
			&& legacyCdclk == 266667);
	CHECK("G33 decodes 4 GHz HPLL selector five",
		intel_g33_cdclk(4000000, 5 << 4, &legacyCdclk)
			&& legacyCdclk == 200000);
	CHECK("G33 rejects unsupported selector six",
		!intel_g33_cdclk(3200000, 6 << 4, &legacyCdclk));
	CHECK("GM45 decodes 4 GHz HPLL low selector",
		intel_gm45_cdclk(4000000, 0, &legacyCdclk)
			&& legacyCdclk == 222222);
	CHECK("GM45 decodes 4 GHz HPLL high selector",
		intel_gm45_cdclk(4000000, 1 << 12, &legacyCdclk)
			&& legacyCdclk == 333333);
	CHECK("GM45 rejects unsupported HPLL VCO",
		!intel_gm45_cdclk(4800000, 0, &legacyCdclk));

	CHECK("G45 combined decoder uses 3.2 GHz VCO and divisor 12",
		intel_legacy_cdclk(0, 0, INTEL_LEGACY_HPLL_G45, &legacyCdclk)
			&& legacyCdclk == 266667);
	CHECK("G45 combined decoder uses 4.8 GHz VCO and divisor 24",
		intel_legacy_cdclk(3, 5 << 4, INTEL_LEGACY_HPLL_G45,
			&legacyCdclk) && legacyCdclk == 200000);
	CHECK("G45 combined decoder rejects reserved HPLL selector",
		!intel_legacy_cdclk(4, 0, INTEL_LEGACY_HPLL_G45, &legacyCdclk));
	CHECK("G33 combined decoder rejects unsupported 6.4 GHz CDCLK pairing",
		!intel_legacy_cdclk(4, 0, INTEL_LEGACY_HPLL_G33, &legacyCdclk));
	CHECK("i965GM combined decoder uses 4 GHz VCO and divisor 12",
		intel_legacy_cdclk(1, 2 << 8, INTEL_LEGACY_HPLL_I965GM,
			&legacyCdclk) && legacyCdclk == 333333);
	CHECK("GM45 combined decoder uses 2.666667 GHz VCO",
		intel_legacy_cdclk(4, 0, INTEL_LEGACY_HPLL_GM45,
			&legacyCdclk) && legacyCdclk == 222222);
	CHECK("combined legacy CDCLK decoder rejects failed GCFGC read",
		!intel_legacy_cdclk(0, 0xffff, INTEL_LEGACY_HPLL_G45,
			&legacyCdclk));
	CHECK("combined legacy CDCLK failure leaves output unchanged",
		(legacyCdclk = 1234,
			!intel_legacy_cdclk(4, 0, INTEL_LEGACY_HPLL_G45,
				&legacyCdclk) && legacyCdclk == 1234));
	CHECK("MCHBAR mirror is usable when host bridge enable is set",
		intel_legacy_mchbar_enabled(0xfee00001));
	CHECK("MCHBAR mirror is rejected when host bridge enable is clear",
		!intel_legacy_mchbar_enabled(0xfee00000));
	CHECK("MCHBAR mirror rejects failed PCI config read",
		!intel_legacy_mchbar_enabled(0xffffffff));
	CHECK("i915G MCHBAR uses DEVEN bit 28",
		intel_legacy_mchbar_enabled(1 << 28, 1 << 28));
	CHECK("i915G MCHBAR rejects clear DEVEN bit 28",
		!intel_legacy_mchbar_enabled(0, 1 << 28));
	CHECK("mobile FSB400 strap gives 100 MHz HRAWCLK",
		intel_i9xx_hrawclk(0, true, &hrawClock)
			&& hrawClock == 100000000);
	CHECK("mobile FSB533 strap gives 133.333 MHz HRAWCLK",
		intel_i9xx_hrawclk(1, true, &hrawClock)
			&& hrawClock == 133333000);
	CHECK("mobile FSB667 strap gives 166.667 MHz HRAWCLK",
		intel_i9xx_hrawclk(3, true, &hrawClock)
			&& hrawClock == 166667000);
	CHECK("mobile FSB800 strap gives 200 MHz HRAWCLK",
		intel_i9xx_hrawclk(2, true, &hrawClock)
			&& hrawClock == 200000000);
	CHECK("mobile FSB1067 strap gives 266.667 MHz HRAWCLK",
		intel_i9xx_hrawclk(6, true, &hrawClock)
			&& hrawClock == 266667000);
	CHECK("mobile FSB1333 strap gives 333.333 MHz HRAWCLK",
		intel_i9xx_hrawclk(7, true, &hrawClock)
			&& hrawClock == 333333000);
	CHECK("desktop FSB400 alternate strap gives 100 MHz HRAWCLK",
		intel_i9xx_hrawclk(5, false, &hrawClock)
			&& hrawClock == 100000000);
	CHECK("desktop FSB533 strap gives 133.333 MHz HRAWCLK",
		intel_i9xx_hrawclk(1, false, &hrawClock)
			&& hrawClock == 133333000);
	CHECK("desktop FSB667 strap gives 166.667 MHz HRAWCLK",
		intel_i9xx_hrawclk(3, false, &hrawClock)
			&& hrawClock == 166667000);
	CHECK("desktop FSB800 strap gives 200 MHz HRAWCLK",
		intel_i9xx_hrawclk(2, false, &hrawClock)
			&& hrawClock == 200000000);
	CHECK("desktop FSB1333 alternate strap gives 333.333 MHz HRAWCLK",
		intel_i9xx_hrawclk(4, false, &hrawClock)
			&& hrawClock == 333333000);
	CHECK("desktop FSB1067 alternate strap gives 266.667 MHz HRAWCLK",
		intel_i9xx_hrawclk(0, false, &hrawClock)
			&& hrawClock == 266667000);
	CHECK("desktop FSB1600 alternate strap gives 400 MHz HRAWCLK",
		intel_i9xx_hrawclk(6, false, &hrawClock)
			&& hrawClock == 400000000);
	CHECK("i9xx HRAWCLK rejects reserved mobile strap",
		!intel_i9xx_hrawclk(4, true, &hrawClock));
	CHECK("i9xx HRAWCLK rejects failed CLKCFG read",
		!intel_i9xx_hrawclk(0xffffffff, false, &hrawClock));
	CHECK("i9xx HRAWCLK failure preserves output",
		(hrawClock = 1234,
			!intel_i9xx_hrawclk(4, true, &hrawClock)
				&& hrawClock == 1234));

	CHECK("915GM low-frequency strap selects 133.333 MHz",
		intel_i915gm_cdclk(1 << 7, &legacyCdclk)
			&& legacyCdclk == 133333);
	CHECK("915GM high display-clock strap selects 333.333 MHz",
		intel_i915gm_cdclk(4 << 4, &legacyCdclk)
			&& legacyCdclk == 333333);
	CHECK("915GM normal strap selects 190 MHz",
		intel_i915gm_cdclk(0, &legacyCdclk) && legacyCdclk == 190000);
	CHECK("945GM low-frequency strap selects 133.333 MHz",
		intel_i945gm_cdclk(1 << 7, &legacyCdclk)
			&& legacyCdclk == 133333);
	CHECK("945GM high display-clock strap selects 320 MHz",
		intel_i945gm_cdclk(4 << 4, &legacyCdclk)
			&& legacyCdclk == 320000);
	CHECK("945GM normal strap selects 200 MHz",
		intel_i945gm_cdclk(0, &legacyCdclk) && legacyCdclk == 200000);
	CHECK("Pineview strap selects 266.667 MHz",
		intel_pineview_cdclk(0 << 4, &legacyCdclk)
			&& legacyCdclk == 266667);
	CHECK("Pineview strap selects 333.333 MHz",
		intel_pineview_cdclk(1 << 4, &legacyCdclk)
			&& legacyCdclk == 333333);
	CHECK("Pineview strap selects 444.444 MHz",
		intel_pineview_cdclk(2 << 4, &legacyCdclk)
			&& legacyCdclk == 444444);
	CHECK("Pineview strap selects 200 MHz",
		intel_pineview_cdclk(5 << 4, &legacyCdclk)
			&& legacyCdclk == 200000);
	CHECK("Pineview strap selects 133.333 MHz",
		intel_pineview_cdclk(6 << 4, &legacyCdclk)
			&& legacyCdclk == 133333);
	CHECK("Pineview strap selects 166.667 MHz",
		intel_pineview_cdclk(7 << 4, &legacyCdclk)
			&& legacyCdclk == 166667);
	CHECK("Pineview reserved strap is rejected",
		!intel_pineview_cdclk(3 << 4, &legacyCdclk));
	CHECK("legacy CDCLK decoder rejects all-ones PCI response",
		!intel_i945gm_cdclk(0xffff, &legacyCdclk));
	CHECK("legacy CDCLK failure leaves output unchanged",
		(legacyCdclk = 1234,
			!intel_pineview_cdclk(3 << 4, &legacyCdclk)
				&& legacyCdclk == 1234));
	CHECK("legacy CDCLK decoder rejects null output",
		!intel_i915gm_cdclk(0, NULL));


	CHECK("Haswell FCLK source selects 800 MHz",
		intel_hsw_bdw_cdclk(1UL << 21, 0xffffffff, false, false, false,
			&legacyCdclk) && legacyCdclk == 800000);
	CHECK("Haswell fuse limit selects 450 MHz",
		intel_hsw_bdw_cdclk(0, 1UL << 24, false, false, false,
			&legacyCdclk) && legacyCdclk == 450000);
	CHECK("Haswell LCPLL selector zero selects 450 MHz",
		intel_hsw_bdw_cdclk(0, 0, false, false, false, &legacyCdclk)
			&& legacyCdclk == 450000);
	CHECK("Haswell ULT selects 450 MHz",
		intel_hsw_bdw_cdclk(1UL << 26, 0, false, true, false,
			&legacyCdclk) && legacyCdclk == 450000);
	CHECK("Haswell ULX selects 337.5 MHz",
		intel_hsw_bdw_cdclk(1UL << 26, 0, false, true, true,
			&legacyCdclk) && legacyCdclk == 337500);
	CHECK("Haswell non-ULT selects 540 MHz",
		intel_hsw_bdw_cdclk(1UL << 26, 0, false, false, false,
			&legacyCdclk) && legacyCdclk == 540000);
	CHECK("Broadwell selector selects 540 MHz",
		intel_hsw_bdw_cdclk(1UL << 26, 0, true, false, false,
			&legacyCdclk) && legacyCdclk == 540000);
	CHECK("Broadwell selector selects 337.5 MHz",
		intel_hsw_bdw_cdclk(2UL << 26, 0, true, false, false,
			&legacyCdclk) && legacyCdclk == 337500);
	CHECK("Broadwell selector selects 675 MHz",
		intel_hsw_bdw_cdclk(3UL << 26, 0, true, false, false,
			&legacyCdclk) && legacyCdclk == 675000);
	CHECK("Haswell ULX PCI IDs are identified exactly",
		intel_is_haswell_ulx_device(0x0a0e)
			&& intel_is_haswell_ulx_device(0x0a1e)
			&& !intel_is_haswell_ulx_device(0x0a06)
			&& !intel_is_haswell_ulx_device(0x0412));
	CHECK("Haswell/Broadwell decoder rejects failed LCPLL read",
		!intel_hsw_bdw_cdclk(0xffffffff, 0, false, false, false,
			&legacyCdclk));
	CHECK("Haswell/Broadwell decoder rejects failed fuse read when needed",
		!intel_hsw_bdw_cdclk(1UL << 26, 0xffffffff, false, false, false,
			&legacyCdclk));
	CHECK("Haswell/Broadwell FCLK selection does not require fuse read",
		intel_hsw_bdw_cdclk(1UL << 21, 0xffffffff, true, false, false,
			&legacyCdclk) && legacyCdclk == 800000);
	CHECK("Haswell/Broadwell failed decode preserves output",
		(legacyCdclk = 1234,
			!intel_hsw_bdw_cdclk(0xffffffff, 0, false, false, false,
				&legacyCdclk) && legacyCdclk == 1234));
	CHECK("Haswell/Broadwell decoder rejects null output",
		!intel_hsw_bdw_cdclk(0, 0, false, false, false, NULL));

	CHECK("VLV CCK HRAW clock decodes 800 MHz HPLL at 200 MHz",
		intel_vlv_cck_hraw_clock(0, 7 | (7 << 8), &hrawClock)
			&& hrawClock == 200000000);
	CHECK("VLV CCK HRAW clock decodes 1600 MHz HPLL at 200 MHz",
		intel_vlv_cck_hraw_clock(1, 15 | (15 << 8), &hrawClock)
			&& hrawClock == 200000000);
	CHECK("VLV CCK HRAW clock decodes 2000 MHz HPLL at 200 MHz",
		intel_vlv_cck_hraw_clock(2, 19 | (19 << 8), &hrawClock)
			&& hrawClock == 200000000);
	CHECK("VLV CCK HRAW clock decodes 2400 MHz HPLL at 200 MHz",
		intel_vlv_cck_hraw_clock(3, 23 | (23 << 8), &hrawClock)
			&& hrawClock == 200000000);
	CHECK("VLV CCK rejects a divider transition in progress",
		!intel_vlv_cck_hraw_clock(0, 7 | (8 << 8), &hrawClock));
	CHECK("VLV CCK rejects a null output pointer",
		!intel_vlv_cck_hraw_clock(0, 3 | (3 << 8), NULL));
	CHECK("VLV CCK rejects an all-ones failed sideband response",
		!intel_vlv_cck_hraw_clock(0xffffffff, 0xffffffff, &hrawClock));
	CHECK("VLV CCK failure leaves output unchanged",
		(hrawClock = 1234,
			!intel_vlv_cck_hraw_clock(0, 3 | (4 << 8), &hrawClock)
				&& hrawClock == 1234));

	CHECK("BXT uses fixed 19.2 MHz clock",
		intel_bxt_backlight_pwm_period(2000, &period) && period == 9600);
	CHECK("BXT CDCLK falls back to 19.2 MHz when DE PLL is disabled",
		intel_bxt_cdclk(0, 0, 0, &cdclkKHz) && cdclkKHz == 19200);
	CHECK("BXT CDCLK rejects enabled but unlocked DE PLL",
		!intel_bxt_cdclk(1UL << 31, 65, 0, &cdclkKHz));
	CHECK("BXT CDCLK rejects zero DE PLL ratio",
		!intel_bxt_cdclk((1UL << 31) | (1UL << 30), 0, 0,
			&cdclkKHz));
	CHECK("BXT CDCLK decodes divide-by-two",
		intel_bxt_cdclk((1UL << 31) | (1UL << 30), 65, 0,
			&cdclkKHz) && cdclkKHz == 624000);
	CHECK("BXT CDCLK decodes divide-by-three",
		intel_bxt_cdclk((1UL << 31) | (1UL << 30), 65, 1UL << 22,
			&cdclkKHz) && cdclkKHz == 416000);
	CHECK("BXT CDCLK decodes divide-by-four",
		intel_bxt_cdclk((1UL << 31) | (1UL << 30), 65, 2UL << 22,
			&cdclkKHz) && cdclkKHz == 312000);
	CHECK("BXT CDCLK decodes divide-by-eight",
		intel_bxt_cdclk((1UL << 31) | (1UL << 30), 65, 3UL << 22,
			&cdclkKHz) && cdclkKHz == 156000);
	CHECK("BXT CDCLK rejects null output",
		!intel_bxt_cdclk(0, 0, 0, NULL));
	CHECK("CNP uses detected 24 MHz raw clock",
		intel_cnp_backlight_pwm_period(24000000, 2000, &period)
			&& period == 12000);
	CHECK("CNP uses detected 19.2 MHz raw clock",
		intel_cnp_backlight_pwm_period(19200000, 2000, &period)
			&& period == 9600);

	CHECK("Gen2 firmware PWM period accepts a non-VBT-derived active value",
		intel_legacy_backlight_active_period_valid(2, 0x1234));
	CHECK("Gen3 firmware PWM period accepts maximum 15-bit value",
		intel_legacy_backlight_active_period_valid(3, 0x7fff));
	CHECK("Gen2/3 firmware PWM period rejects 16-bit overflow",
		!intel_legacy_backlight_active_period_valid(3, 0x8000));
	CHECK("Gen4 firmware PWM period accepts maximum 16-bit value",
		intel_legacy_backlight_active_period_valid(4, 0xffff));
	CHECK("Legacy firmware PWM period rejects zero",
		!intel_legacy_backlight_active_period_valid(4, 0));
	CHECK("Legacy firmware PWM period rejects unsupported generation",
		!intel_legacy_backlight_active_period_valid(5, 1000));

	CHECK("Gen2/3 applies divide-by-32 time base",
		intel_i9xx_backlight_pwm_period(200000000, 1000, &period)
			&& period == 6250);
	CHECK("Gen2/3 period accepts the largest 15-bit count",
		intel_i9xx_backlight_pwm_period(1048544000, 1000, &period)
			&& period == 0x7fff);
	CHECK("Gen2/3 period rejects a count above 15-bit field",
		!intel_i9xx_backlight_pwm_period(1048576000, 1000, &period));
	CHECK("Gen4 applies divide-by-128 time base",
		intel_i965_backlight_pwm_period(200000000, 1000, &period)
			&& period == 1563);
	CHECK("PCH legacy period uses raw clock divided by 128",
		intel_pch_backlight_pwm_period(24000000, 1000, &period)
			&& period == 188);
	CHECK("SPT default increment is 16",
		intel_spt_backlight_pwm_period(1000, false, &period)
			&& period == 1500);
	CHECK("SPT alternate increment is 128",
		intel_spt_backlight_pwm_period(1000, true, &period)
			&& period == 188);
	CHECK("LPT-H default increment is 128",
		intel_lpt_backlight_pwm_period(true, 1000, false, &period)
			&& period == 1055);
	CHECK("LPT-H alternate increment is 16",
		intel_lpt_backlight_pwm_period(true, 1000, true, &period)
			&& period == 8438);
	CHECK("LPT-LP uses 24 MHz clock",
		intel_lpt_backlight_pwm_period(false, 1000, false, &period)
			&& period == 188);
	CHECK("VLV mux-clear uses 25 MHz and increment 16",
		intel_vlv_backlight_pwm_period(false, false, 0, 1000, &period)
			&& period == 1563);
	CHECK("CHV mux-clear uses 19.2 MHz and increment 16",
		intel_vlv_backlight_pwm_period(true, false, 0, 1000, &period)
			&& period == 1200);
	CHECK("VLV mux-set uses raw clock and increment 128",
		intel_vlv_backlight_pwm_period(false, true, 24000000, 1000, &period)
			&& period == 188);
	CHECK("VLV mux-set rejects an unknown raw clock",
		!intel_vlv_backlight_pwm_period(false, true, 0, 1000, &period));
	CHECK("CHV mux-set uses detected raw clock and increment 128",
		intel_vlv_backlight_pwm_period(true, true, 19200000, 1000, &period)
			&& period == 150);
	CHECK("period calculation rounds to nearest count",
		intel_backlight_pwm_period(1001, 2, 1000, &period)
			&& period == 501);
	CHECK("period calculation rounds down below half",
		intel_backlight_pwm_period(1000, 3, 1000, &period)
			&& period == 333);
	CHECK("maximum 16-bit period is accepted",
		intel_backlight_pwm_period(65535, 1, 0xffff, &period)
			&& period == 65535);
	CHECK("period above 16-bit field is rejected",
		!intel_backlight_pwm_period(65536, 1, 0xffff, &period));
	CHECK("frequency above clock is rejected",
		!intel_backlight_pwm_period(1000, 1001, 0xffff, &period));
	CHECK("zero clock is rejected",
		!intel_backlight_pwm_period(0, 1000, 0xffff, &period));
	CHECK("zero frequency is rejected",
		!intel_backlight_pwm_period(19200000, 0, 0xffff, &period));
	CHECK("zero multiplier is rejected",
		!intel_backlight_pwm_period_scaled(19200000, 1000, 0,
			0xffff, &period));
	CHECK("zero maximum field is rejected",
		!intel_backlight_pwm_period(19200000, 1000, 0, &period));
	CHECK("null result pointer is rejected",
		!intel_backlight_pwm_period(19200000, 1000, 0xffff, NULL));
	CHECK("invalid calculation does not overwrite output",
		(period = 1234,
			!intel_backlight_pwm_period(0, 1000, 0xffff, &period)
				&& period == 1234));

	intel_bxt_port_pll_configuration bxtPortConfig;
	intel_bxt_port_pll_register_state bxtRegisterState;
	CHECK("BXT DP port configuration builds masked PLL register state",
		intel_bxt_port_pll_configuration_for_dp(1, 162000, &bxtPortConfig)
			&& intel_bxt_port_pll_register_state_for_configuration(
				&bxtPortConfig, &bxtRegisterState)
			&& bxtRegisterState.ebb0 == ((4UL << 13) | (2UL << 8))
			&& bxtRegisterState.pll0 == 32
			&& bxtRegisterState.pll1 == (1UL << 8)
			&& bxtRegisterState.pll2 == 1677722
			&& bxtRegisterState.pll3 == (1UL << 16));
	CHECK("BXT DP register state encodes calibration and lane stagger",
		bxtRegisterState.pll6 == (4UL | (9UL << 8) | (3UL << 16))
			&& bxtRegisterState.pll8 == 8
			&& bxtRegisterState.pll9 == (5UL << 1)
			&& bxtRegisterState.pll10 == ((1UL << 27) | (15UL << 10))
			&& bxtRegisterState.ebb4 == (1UL << 13)
			&& bxtRegisterState.pcsdw12 == ((1UL << 6) | 0x0d));
	CHECK("BXT HDMI port configuration builds fractional PLL state",
		intel_bxt_port_pll_configuration_for_hdmi(2, 148500,
			&bxtPortConfig)
			&& intel_bxt_port_pll_register_state_for_configuration(
				&bxtPortConfig, &bxtRegisterState)
			&& bxtRegisterState.pll0 == (bxtPortConfig.hdmi.m2 >> 22)
			&& bxtRegisterState.pll2
				== (bxtPortConfig.hdmi.m2 & 0x3fffff)
			&& bxtRegisterState.pll1 == (1UL << 8));
	CHECK("BXT register-state builder rejects invalid configuration",
		(bxtPortConfig.port = 0,
			!intel_bxt_port_pll_register_state_for_configuration(
				&bxtPortConfig, &bxtRegisterState)));
	CHECK("BXT register-state builder rejects null output",
		!intel_bxt_port_pll_register_state_for_configuration(
			&bxtPortConfig, NULL));

	intel_bxt_port_pll_register_state bxtReadback = bxtRegisterState;
	uint32 bxtMismatches = 0xffffffff;
	CHECK("BXT PLL register readback accepts an exact masked match",
		intel_bxt_port_pll_register_states_match(&bxtRegisterState,
			&bxtReadback, &bxtMismatches) && bxtMismatches == 0);
	bxtReadback.pll6 ^= 1;
	bxtReadback.pll10 ^= 1UL << 10;
	CHECK("BXT PLL readback reports each mismatched register",
		(!intel_bxt_port_pll_register_states_match(&bxtRegisterState,
			&bxtReadback, &bxtMismatches))
			&& bxtMismatches
				== (INTEL_BXT_PLL_STATE_MISMATCH_PLL6
					| INTEL_BXT_PLL_STATE_MISMATCH_PLL10));
	CHECK("BXT PLL readback rejects null expected state",
		!intel_bxt_port_pll_register_states_match(NULL, &bxtReadback,
			&bxtMismatches));
	CHECK("BXT PLL readback rejects null mismatch output",
		!intel_bxt_port_pll_register_states_match(&bxtRegisterState,
			&bxtReadback, NULL));

	intel_bxt_port_pll_raw_register_state bxtRawReadback = {};
	bxtRawReadback.ebb0 = bxtRegisterState.ebb0 | 0x80000000;
	bxtRawReadback.ebb4 = bxtRegisterState.ebb4 | (1UL << 14);
	bxtRawReadback.pll0 = bxtRegisterState.pll0 | 0xffff0000;
	bxtRawReadback.pll1 = bxtRegisterState.pll1 | 0x80000000;
	bxtRawReadback.pll2 = bxtRegisterState.pll2 | 0xffc00000;
	bxtRawReadback.pll3 = bxtRegisterState.pll3 | 0x80000000;
	bxtRawReadback.pll6 = bxtRegisterState.pll6 | 0xffe00000;
	bxtRawReadback.pll8 = bxtRegisterState.pll8 | 0xfffffc00;
	bxtRawReadback.pll9 = bxtRegisterState.pll9 | 0xfffffff0;
	bxtRawReadback.pll10 = bxtRegisterState.pll10 | (1UL << 31);
	bxtRawReadback.pcsdw12 = bxtRegisterState.pcsdw12 | 0xffffffc0;
	intel_bxt_port_pll_register_state bxtCapturedState = {};
	intel_bxt_port_pll_readback_status bxtReadbackStatus = {};
	CHECK("BXT readback capture masks reserved bits and records enabled/locked",
		intel_bxt_port_pll_readback_capture(&bxtRawReadback,
			(1UL << 31) | (1UL << 30), true, &bxtCapturedState,
			&bxtReadbackStatus)
			&& intel_bxt_port_pll_register_states_match(&bxtRegisterState,
				&bxtCapturedState, &bxtMismatches)
			&& bxtReadbackStatus.enabled && bxtReadbackStatus.locked);
	CHECK("BXT readback capture reports an enabled but unlocked PLL",
		intel_bxt_port_pll_readback_capture(&bxtRawReadback,
			1UL << 31, true, &bxtCapturedState, &bxtReadbackStatus)
			&& bxtReadbackStatus.enabled && !bxtReadbackStatus.locked);
	CHECK("BXT readback capture rejects a disabled PLL",
		!intel_bxt_port_pll_readback_capture(&bxtRawReadback, 0, true,
			&bxtCapturedState, &bxtReadbackStatus));
	CHECK("BXT readback capture requires the PLL power domain",
		!intel_bxt_port_pll_readback_capture(&bxtRawReadback,
			(1UL << 31) | (1UL << 30), false, &bxtCapturedState,
			&bxtReadbackStatus));
	CHECK("BXT readback capture rejects null raw register state",
		!intel_bxt_port_pll_readback_capture(NULL,
			(1UL << 31) | (1UL << 30), true, &bxtCapturedState,
			&bxtReadbackStatus));
	CHECK("BXT readback capture rejects null status output",
		!intel_bxt_port_pll_readback_capture(&bxtRawReadback,
			(1UL << 31) | (1UL << 30), true, &bxtCapturedState, NULL));

	intel_bxt_port_phy_channel bxtMapping = {};
	CHECK("BXT port A maps to single-channel PHY1 channel zero",
		intel_bxt_port_phy_channel_for_port(false, 1, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY1
			&& bxtMapping.channel == 0
			&& bxtMapping.power_request_mask == (1UL << 1)
			&& !bxtMapping.dual_channel_phy);
	CHECK("BXT port B maps to PHY0 channel zero",
		intel_bxt_port_phy_channel_for_port(false, 2, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY0
			&& bxtMapping.channel == 0
			&& bxtMapping.power_request_mask == 1
			&& bxtMapping.dual_channel_phy);
	CHECK("BXT port C maps to PHY0 channel one",
		intel_bxt_port_phy_channel_for_port(false, 3, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY0
			&& bxtMapping.channel == 1
			&& bxtMapping.power_request_mask == 1
			&& bxtMapping.dual_channel_phy);
	CHECK("GLK port A maps to PHY1 channel zero",
		intel_bxt_port_phy_channel_for_port(true, 1, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY1
			&& bxtMapping.channel == 0
			&& bxtMapping.power_request_mask == (1UL << 3)
			&& !bxtMapping.dual_channel_phy);
	CHECK("GLK port B maps to PHY0 channel zero",
		intel_bxt_port_phy_channel_for_port(true, 2, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY0
			&& bxtMapping.channel == 0
			&& bxtMapping.power_request_mask == 1
			&& !bxtMapping.dual_channel_phy);
	CHECK("GLK port C maps to PHY2 channel zero",
		intel_bxt_port_phy_channel_for_port(true, 3, &bxtMapping)
			&& bxtMapping.phy == INTEL_BXT_DPIO_PHY2
			&& bxtMapping.channel == 0
			&& bxtMapping.power_request_mask == (1UL << 1)
			&& !bxtMapping.dual_channel_phy);
	CHECK("BXT port-to-PHY mapping rejects invalid port",
		!intel_bxt_port_phy_channel_for_port(false, 0, &bxtMapping));
	CHECK("BXT port-to-PHY mapping rejects null output",
		!intel_bxt_port_phy_channel_for_port(false, 1, NULL));


	intel_bxt_port_phy_channel readyMapping = {};
	CHECK("BXT PHY readiness accepts requested, powered, deasserted PHY",
		intel_bxt_port_phy_channel_for_port(false, 2, &readyMapping)
			&& intel_bxt_dpio_phy_is_ready(&readyMapping, 1,
				(1UL << 16), 1UL << 31));
	CHECK("BXT PHY readiness rejects missing power request",
		!intel_bxt_dpio_phy_is_ready(&readyMapping, 0,
			(1UL << 16), 1UL << 31));
	CHECK("BXT PHY readiness rejects unsettled all-ones readback",
		!intel_bxt_dpio_phy_is_ready(&readyMapping, 1,
			(1UL << 16) | (1UL << 7), 1UL << 31));
	CHECK("BXT PHY readiness rejects missing power-good status",
		!intel_bxt_dpio_phy_is_ready(&readyMapping, 1, 0, 1UL << 31));
	CHECK("BXT PHY readiness rejects PHY held in common reset",
		!intel_bxt_dpio_phy_is_ready(&readyMapping, 1,
			(1UL << 16), 0));
	CHECK("BXT PHY readiness rejects null mapping",
		!intel_bxt_dpio_phy_is_ready(NULL, 1, (1UL << 16), 1UL << 31));
	CHECK("GLK PHY readiness uses its port-specific power request mask",
		intel_bxt_port_phy_channel_for_port(true, 1, &readyMapping)
			&& intel_bxt_dpio_phy_is_ready(&readyMapping, 1UL << 3,
				(1UL << 16), 1UL << 31));

	if (sFailures != 0) {
		printf("%ld Intel backlight PWM test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Intel backlight PWM period tests passed\n");
	return 0;
}
