/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "intel_gen12_scanout_validation.h"
#include "intel_extreme.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #expr); \
	return 1; \
} } while (0)

int
main()
{
	// Xe3 must remain a distinct architecture, not fall through to Gen12.
	DeviceType alderLake(INTEL_MODEL_ALDM);
	CHECK(alderLake.InGroup(INTEL_GROUP_ALD));
	CHECK(!alderLake.InGroup(INTEL_GROUP_TGL));
	CHECK(alderLake.Generation() == 12);
	CHECK(alderLake.DisplayIPVersion() == 1300);

	// Tiger Lake is Gen12 graphics with display IP 12. Alder Lake-P is
	// also Gen12 graphics, but uses the distinct display IP 13.
	DeviceType tigerLake(INTEL_MODEL_TGLM);
	CHECK(tigerLake.Generation() == 12);
	CHECK(tigerLake.DisplayIPVersion() == 1200);
	CHECK(tigerLake.DisplayIPVersion() != alderLake.DisplayIPVersion());

	DeviceType xe3(INTEL_MODEL_XE3);
	CHECK(xe3.InGroup(INTEL_GROUP_XE3));
	CHECK(!xe3.InGroup(INTEL_GROUP_TGL));
	CHECK(!xe3.InGroup(INTEL_GROUP_ALD));
	CHECK(xe3.Generation() == 15);

	CHECK(intel_tgl_scaling_is_supported(1920, 1080, 1920, 1080));
	CHECK(intel_tgl_scaling_is_supported(1280, 720, 1920, 1080));
	CHECK(intel_tgl_scaling_is_supported(900, 800, 800, 800));
	CHECK(!intel_tgl_scaling_is_supported(901, 800, 800, 800));
	CHECK(!intel_tgl_scaling_is_supported(17, 17, 16, 16));
	CHECK(!intel_tgl_scaling_is_supported(0, 800, 800, 800));
	CHECK(intel_tgl_scaling_is_supported(0xffffffff, 0xffffffff,
		0xffffffff, 0xffffffff));
	CHECK(!intel_tgl_scaling_is_supported(0xffffffff, 0xffffffff, 1, 1));

	// The active Tiger Lake DP path is fixed to a 2.7-Gbit/s link.
	CHECK(intel_tgl_dp_link_bandwidth_is_sufficient(148500, 24, 4, 270000));
	CHECK(intel_tgl_dp_link_bandwidth_is_sufficient(297000, 24, 4, 270000));
	CHECK(!intel_tgl_dp_link_bandwidth_is_sufficient(594000, 24, 4, 270000));
	CHECK(!intel_tgl_dp_link_bandwidth_is_sufficient(297000, 30, 4, 270000));
	CHECK(intel_tgl_dp_link_bandwidth_is_sufficient(594000, 24, 4, 540000));
	CHECK(!intel_tgl_dp_link_bandwidth_is_sufficient(148500, 24, 0, 270000));

	CHECK(intel_tgl_raw_clock_value(1u << 8) == (23u << 16));
	CHECK(intel_tgl_raw_clock_value(0) == ((18u << 16)
		| (1u << 11) | (4u << 26)));

	const uint32 cdclkPll = (1u << 31) | (1u << 30) | 20u;
	CHECK(intel_tgl_cdclk_state_is_ready(cdclkPll, 344));
	CHECK(!intel_tgl_cdclk_state_is_ready(1u << 31, 344));
	CHECK(!intel_tgl_cdclk_state_is_ready(1u << 30, 344));
	CHECK(!intel_tgl_cdclk_state_is_ready((1u << 31) | (1u << 30), 344));
	CHECK(!intel_tgl_cdclk_state_is_ready(cdclkPll, 343));
	CHECK(!intel_tgl_cdclk_state_is_ready(cdclkPll, 344 | (2u << 22)));

	// Tiger Lake PRM Vol. 12 display voltage level thresholds.
	CHECK(intel_tgl_cdclk_voltage_level(307200, 594000) == 0);
	CHECK(intel_tgl_cdclk_voltage_level(312000, 594000) == 0);
	CHECK(intel_tgl_cdclk_voltage_level(312500, 594000) == 1);
	CHECK(intel_tgl_cdclk_voltage_level(326400, 594000) == 1);
	CHECK(intel_tgl_cdclk_voltage_level(326500, 594000) == 3);
	CHECK(intel_tgl_cdclk_voltage_level(556800, 594001) == 2);
	CHECK(intel_tgl_cdclk_voltage_level(556801, 594001) == 3);
	CHECK(intel_tgl_cdclk_voltage_level(307200, 594001) == 2);
	CHECK(intel_tgl_cdclk_voltage_level(648000, 594000) == 3);

	// Tiger Lake PRM Vol. 12 CDCLK PLL ratio/divider table.
	const uint32 pllEnabled = (1u << 31) | (1u << 30);
	const uint32 ref24 = 0u << 29;
	const uint32 ref19_2 = 1u << 29;
	const uint32 ref38_4 = 2u << 29;
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref24,
		pllEnabled | 15u, 359));
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref24,
		pllEnabled | 54u, (1u << 22) | 647u));
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref19_2,
		pllEnabled | 68u, (1u << 22) | 651u));
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref19_2,
		pllEnabled | 58u, 1112u));
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref38_4,
		pllEnabled | 9u, 344u));
	CHECK(intel_tgl_cdclk_configuration_is_valid(ref38_4,
		pllEnabled | 34u, 1304u));
	CHECK(!intel_tgl_cdclk_configuration_is_valid(ref24,
		pllEnabled | 18u, 344u));
	CHECK(!intel_tgl_cdclk_configuration_is_valid(ref19_2,
		pllEnabled | 68u, 1304u));
	CHECK(!intel_tgl_cdclk_configuration_is_valid(3u << 29,
		pllEnabled | 18u, 344u));

	intel_tgl_procmon_values procmon;
	CHECK(intel_tgl_get_procmon_values(0u << 24, procmon));
	CHECK(procmon.dw1 == 0x00000000 && procmon.dw9 == 0x62ab67bb
		&& procmon.dw10 == 0x51914f96);
	CHECK(intel_tgl_get_procmon_values((1u << 24) | (0u << 26), procmon));
	CHECK(procmon.dw9 == 0x86e172c7 && procmon.dw10 == 0x77ca5eab);
	CHECK(intel_tgl_get_procmon_values((1u << 24) | (1u << 26), procmon));
	CHECK(procmon.dw9 == 0x93f87fe1 && procmon.dw10 == 0x8ae871c5);
	CHECK(intel_tgl_get_procmon_values((2u << 24) | (0u << 26), procmon));
	CHECK(procmon.dw9 == 0x98fa82dd && procmon.dw10 == 0x89e46dc1);
	CHECK(intel_tgl_get_procmon_values((2u << 24) | (1u << 26), procmon));
	CHECK(procmon.dw1 == 0x00440000 && procmon.dw9 == 0x9a00ab25
		&& procmon.dw10 == 0x8ae38ff1);
	CHECK(!intel_tgl_get_procmon_values((0u << 24) | (1u << 26), procmon));
	CHECK(!intel_tgl_get_procmon_values((3u << 24), procmon));
	CHECK(!intel_tgl_get_procmon_values((1u << 24) | (2u << 26), procmon));


	// ADL-P Display 13 MBUS DBOX credits include the TGL+ B2B controls
	// and the ADL-P-specific Wa_22010947358 A-credit values.
	{
		uint32 value = 0;
		CHECK(intel_adlp_mbus_dbox_control_value(0, 1u << 0, value));
		CHECK(value == 0x01038806);
		CHECK(intel_adlp_mbus_dbox_control_value(1, 1u << 1, value));
		CHECK(value == 0x01038806);
		CHECK(intel_adlp_mbus_dbox_control_value(0,
			(1u << 0) | (1u << 1), value));
		CHECK(value == 0x01038804);
		CHECK(intel_adlp_mbus_dbox_control_value(1,
			(1u << 0) | (1u << 1), value));
		CHECK(value == 0x01038804);
		CHECK(!intel_adlp_mbus_dbox_control_value(2, 1u << 0, value));
		CHECK(!intel_adlp_mbus_dbox_control_value(0, 1u << 2, value));
		CHECK(!intel_adlp_mbus_dbox_control_value(0, 0, value));
	}


	// MBUS_CTL pipe select depends on the transition: select the joined
	// pipe only when it is not being modeset; otherwise select NONE.
	{
		uint32 value = 0;
		CHECK(intel_adlp_mbus_join_control_value(1u << 0, 0, value));
		CHECK(value == 0xc0000000);
		CHECK(intel_adlp_mbus_join_control_value(1u << 1, 1, value));
		CHECK(value == 0xc4000000);
		CHECK(intel_adlp_mbus_join_control_value(1u << 0, 7, value));
		CHECK(value == 0xdc000000);
		CHECK(intel_adlp_mbus_join_control_value(3u, 7, value));
		CHECK(value == 0x1c000000);
		CHECK(intel_adlp_mbus_join_control_value(3u, 0, value));
		CHECK(value == 0x00000000);
		CHECK(intel_adlp_mbus_join_control_value(3u, 1, value));
		CHECK(value == 0x04000000);
		CHECK(!intel_adlp_mbus_join_control_value(0, 7, value));
		CHECK(!intel_adlp_mbus_join_control_value(1u << 2, 7, value));
		CHECK(!intel_adlp_mbus_join_control_value(1u << 0, 1, value));
		CHECK(!intel_adlp_mbus_join_control_value(3u, 2, value));
	}


	// DBUF slices needed by the new DDB layout are enabled before the DDB
	// update; obsolete slices are disabled only after the update.
	{
		intel_adlp_dbuf_transition transition = {};
		CHECK(intel_adlp_compute_dbuf_transition(0x3, 0x6, 0x0f,
			transition));
		CHECK(transition.preDdbSlices == 0x7);
		CHECK(transition.postDdbSlices == 0x6);
		CHECK(transition.enableBeforeDdb == 0x4);
		CHECK(transition.disableAfterDdb == 0x1);
		CHECK(intel_adlp_compute_dbuf_transition(0x6, 0x6, 0x0f,
			transition));
		CHECK(transition.preDdbSlices == 0x6
			&& transition.enableBeforeDdb == 0
			&& transition.disableAfterDdb == 0);
		CHECK(!intel_adlp_compute_dbuf_transition(0x10, 0x1, 0x0f,
			transition));
		CHECK(!intel_adlp_compute_dbuf_transition(0x1, 0x10, 0x0f,
			transition));
	}

	// Display 13 DBUF slice IDs are zero-based, while the register
	// addresses retain the older S1..S4 physical ordering.
	{
		uint32 offset = 0;
		CHECK(intel_adlp_dbuf_ctl_register_offset(0, offset)
			&& offset == 0x45008);
		CHECK(intel_adlp_dbuf_ctl_register_offset(1, offset)
			&& offset == 0x44fe8);
		CHECK(intel_adlp_dbuf_ctl_register_offset(2, offset)
			&& offset == 0x44300);
		CHECK(intel_adlp_dbuf_ctl_register_offset(3, offset)
			&& offset == 0x44304);
		CHECK(!intel_adlp_dbuf_ctl_register_offset(4, offset));
	}

	// Alder Lake-P Display IP 13 DBUF slice table. Masks are zero-based
	// S0..S3 in bits 0..3. Only single-pipe A/B configurations have joined-MBUS
	// entries; all unsupported join/configuration pairs fail closed.
	// Match i915's active-pipe -> MBUS topology selection. Joined mode is
	// selected only for a lone A or B pipe; all other known combinations
	// are unjoined.
	CHECK(!intel_adlp_mbus_is_joined(0));
	CHECK(intel_adlp_mbus_is_joined(1u));
	CHECK(intel_adlp_mbus_is_joined(2u));
	for (uint32 activePipes = 3; activePipes <= 0x0f; activePipes++)
		CHECK(!intel_adlp_mbus_is_joined(activePipes));
	CHECK(!intel_adlp_mbus_is_joined(1u << 4));

	intel_adlp_dbuf_transition adlpTransition;
	uint32 dbufCtl = 0x00001234;
	CHECK(intel_adlp_dbuf_power_request_value(dbufCtl, true)
		== (dbufCtl | 0x80000000));
	CHECK(intel_adlp_dbuf_power_request_value(dbufCtl | 0x80000000,
		false) == dbufCtl);
	CHECK(intel_adlp_dbuf_power_state_matches(0xc0000000, true));
	CHECK(intel_adlp_dbuf_power_state_matches(0x00000000, false));
	CHECK(!intel_adlp_dbuf_power_state_matches(0x40000000, true));
	CHECK(!intel_adlp_dbuf_power_state_matches(0x40000000, false));
	CHECK(!intel_adlp_dbuf_power_state_matches(0x80000000, true));

	// An enable failure occurs before DDB changes: retain the old layout.
	// A disable failure occurs after DDB changes: keep the failed slice on.
	{
		intel_adlp_dbuf_recovery recovery = {};
		CHECK(intel_adlp_compute_dbuf_recovery(0x03, 0x06, 0x04,
			0, 0x0f, recovery));
		CHECK(recovery.requestSlices == 0x03);
		CHECK(recovery.requiredPoweredSlices == 0x03);
		CHECK(!recovery.ddbMayProceed && recovery.preserveOldDdb
			&& recovery.degraded);

		CHECK(intel_adlp_compute_dbuf_recovery(0x03, 0x06, 0,
			0x01, 0x0f, recovery));
		CHECK(recovery.requestSlices == 0x07);
		CHECK(recovery.requiredPoweredSlices == 0x07);
		CHECK(recovery.ddbMayProceed && !recovery.preserveOldDdb
			&& recovery.degraded);

		CHECK(!intel_adlp_compute_dbuf_recovery(0x03, 0x06, 0x01,
			0, 0x0f, recovery));
		CHECK(!intel_adlp_compute_dbuf_recovery(0x03, 0x06, 0,
			0x04, 0x0f, recovery));
		CHECK(!intel_adlp_compute_dbuf_recovery(0x03, 0x06, 0x04,
			0x01, 0x0f, recovery));
		CHECK(!intel_adlp_compute_dbuf_recovery(0x10, 0x06, 0x10,
			0, 0x0f, recovery));
	}

	CHECK(intel_adlp_supported_dbuf_slice_mask() == 0x0f);
	CHECK(intel_adlp_compute_dbuf_transition(0x03, 0x0c,
		intel_adlp_supported_dbuf_slice_mask(), adlpTransition));
	CHECK(adlpTransition.preDdbSlices == 0x0f);
	CHECK(adlpTransition.postDdbSlices == 0x0c);
	CHECK(!intel_adlp_compute_dbuf_transition(0x10, 0x01,
		intel_adlp_supported_dbuf_slice_mask(), adlpTransition));

	CHECK(intel_adlp_dbuf_slice_mask(0, 1u, true) == 0x0f);
	CHECK(intel_adlp_dbuf_slice_mask(1, 2u, true) == 0x0f);
	CHECK(intel_adlp_dbuf_slice_mask(0, 1u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 2u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(0, 3u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 3u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(2, 4u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(0, 5u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(2, 5u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(1, 6u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(2, 6u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(0, 7u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 7u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(2, 7u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 8u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(0, 9u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(3, 9u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 10u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 10u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(0, 11u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 11u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 11u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(2, 12u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 12u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(0, 13u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(2, 13u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 13u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 14u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(2, 14u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 14u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(0, 15u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(1, 15u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(2, 15u, false) == 0x0c);
	CHECK(intel_adlp_dbuf_slice_mask(3, 15u, false) == 0x03);
	CHECK(intel_adlp_dbuf_slice_mask(0, 3u, true) == 0);
	CHECK(intel_adlp_dbuf_slice_mask(0, 1u << 4, false) == 0);
	CHECK(intel_adlp_dbuf_slice_mask(4, 1u, true) == 0);
	CHECK(intel_adlp_dbuf_slice_mask(0, 0, false) == 0);


	// ADL-P DDB allocation: use synthetic geometry (four 1024-block
	// slices) so the policy test does not invent the platform's real size.
	const uint32 adlpABWidths[4] = {1920, 1920, 0, 0};
	intel_adlp_ddb_entry adlpA;
	intel_adlp_ddb_entry adlpB;
	CHECK(intel_adlp_compute_ddb_entry(0, 3u, false,
		adlpABWidths, 4096, 4, adlpA));
	CHECK(intel_adlp_compute_ddb_entry(1, 3u, false,
		adlpABWidths, 4096, 4, adlpB));
	CHECK(adlpA.absoluteStart == 0 && adlpA.absoluteEnd == 2048);
	CHECK(adlpB.absoluteStart == 2048 && adlpB.absoluteEnd == 4096);
	CHECK(adlpB.mbusOffset == 2048 && adlpB.start == 0
		&& adlpB.end == 2048);
	CHECK(intel_adlp_ddb_allocations_are_valid(3u, false,
		adlpABWidths, 4096, 4));

	// A and D share S1/S2; the 2048-block range is divided by horizontal
	// width, and the resulting absolute ranges are adjacent, not overlapping.
	const uint32 adlpADWidths[4] = {1920, 0, 0, 1280};
	intel_adlp_ddb_entry adlpD;
	CHECK(intel_adlp_compute_ddb_entry(0, 9u, false,
		adlpADWidths, 4096, 4, adlpA));
	CHECK(intel_adlp_compute_ddb_entry(3, 9u, false,
		adlpADWidths, 4096, 4, adlpD));
	CHECK(adlpA.absoluteStart == 0 && adlpA.absoluteEnd == 1228);
	CHECK(adlpD.absoluteStart == 1228 && adlpD.absoluteEnd == 2048);
	CHECK(intel_adlp_ddb_allocations_are_valid(9u, false,
		adlpADWidths, 4096, 4));

	const uint32 adlpBadWidths[4] = {1920, 0, 0, 0};
	CHECK(!intel_adlp_ddb_allocations_are_valid(9u, false,
		adlpBadWidths, 4096, 4));
	CHECK(!intel_adlp_ddb_allocations_are_valid(3u, false,
		adlpABWidths, 4095, 4));
	CHECK(!intel_adlp_ddb_allocations_are_valid(3u, false,
		adlpABWidths, 4096, 3));
	CHECK(!intel_adlp_compute_ddb_entry(2, 3u, false,
		adlpABWidths, 4096, 4, adlpA));
	// Exercise every supported unjoined ADL-P pipe topology with equal
	// widths. Joined single-pipe A/B topologies consume the full four-slice
	// range and are checked separately.
	const uint32 adlpAllWidths[4] = {1920, 1920, 1920, 1920};
	for (uint32 active = 1; active <= 0x0f; active++) {
		CHECK(intel_adlp_ddb_allocations_are_valid(active, false,
			adlpAllWidths, 4096, 4));
	}
	CHECK(intel_adlp_ddb_allocations_are_valid(1u, true,
		adlpAllWidths, 4096, 4));
	CHECK(intel_adlp_ddb_allocations_are_valid(2u, true,
		adlpAllWidths, 4096, 4));
	CHECK(!intel_adlp_ddb_allocations_are_valid(3u, true,
		adlpAllWidths, 4096, 4));

	CHECK(intel_tgl_required_power_well_for_pipe_mask(0) == 0);
	CHECK(intel_tgl_basic_dbuf_slice_mask(0) == 0);
	CHECK(intel_tgl_basic_plane_buffer_config(0) == 0x009f0000);
	CHECK(intel_tgl_basic_plane_buffer_config(1) == 0x013f00a0);
	CHECK(intel_tgl_basic_plane_buffer_config(2) == 0x01df0140);
	CHECK(intel_tgl_basic_plane_buffer_config(3) == 0x027f01e0);
	CHECK(intel_tgl_basic_plane_buffer_config(4) == 0);
	for (uint32 pipeMask = 1; pipeMask <= 0x0f; pipeMask++) {
		uint32 expectedPowerWell = (pipeMask & 8) != 0 ? 5
			: (pipeMask & 4) != 0 ? 4
			: (pipeMask & 2) != 0 ? 3 : 1;
		CHECK(intel_tgl_required_power_well_for_pipe_mask(pipeMask)
			== expectedPowerWell);
		CHECK(intel_tgl_basic_dbuf_slice_mask(pipeMask) == 3);
	}
	CHECK(intel_tgl_required_power_well_for_pipe_mask(0x10) == 0);
	CHECK(intel_tgl_basic_dbuf_slice_mask(0x10) == 0);

	const uint32 enabled = 1u << 31;
	const uint32 tileMask = 7u << 10;
	const uint32 formatMask = (0x1fu << 23) | (0x7fu << 16);
	const uint32 format32 = 4u << 24;
	const uint32 base = 0x00400000;
	const uint32 pitch = 8192;
	const uint32 offset = (2u << 16) | 4u;
	const uint32 size = (1079u << 16) | 1919u;
	intel_gen12_scanout_plane plane = {};
	plane.control = enabled | format32;
	plane.surface = base;
	plane.stride = pitch / 64;
	plane.offset = offset;
	plane.size = size;
	plane.position = 0;
	plane.watermark0 = (1UL << 31) | (2UL << 14) | 160;
	plane.bufferConfig = 0x009f0000; // PRM basic allocation: blocks 0-159.

	CHECK(intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));

	plane.colorControl = 1u << 4;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.colorControl = 1u << 31;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	// RGB CPU scanout must not inherit firmware CSC or gamma processing.
	plane.colorControl = 1u << 23; // Pipe CSC
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.colorControl = 1u << 21; // Plane CSC
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.colorControl = 1u << 20; // Plane input CSC
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.colorControl = 1u << 30; // Deprecated pipe gamma
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.colorControl = 0;

	// A disabled or empty level-zero watermark is not safe for an enabled
	// display plane.
	plane.watermark0 = 0;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.watermark0 = (1UL << 31) | (2UL << 14) | 160;
	plane.bufferConfig = 0x000f0000; // Only 16 blocks are reserved.
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.bufferConfig = 0x009f0000;
	plane.watermarkHigh[0] = 1UL << 31;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.watermarkHigh[0] = 0;

	plane.control |= 1u << 10;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | 1u;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 15);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 4);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 8);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 9);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 20);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 4);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 21);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 19);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 3);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 14);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 5);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32 | (1u << 13);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, pitch / 64, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, pitch));
	plane.control = enabled | format32;
	plane.stride = 2049;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2049, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)pitch * 1082, 2049 * 64));

	// Display version 13 has a distinct larger stride allowance. The caller
	// must pass the display-version-specific limit; it is not inferred from
	// the GPU generation.
	// Tiger Lake has an 11-bit stride field and a 32 KiB byte limit.
	// Alder Lake display version 13 widens the field to 12 bits and permits
	// 128 KiB. The byte limit remains independently enforced.
	plane.stride = 2048;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, offset, size, 0, 4,
		4096, 32 * 1024, (uint64)128 * 1024 * 1082, 128 * 1024));
	const uint32 alderLakePitch = 2048 * 64;
	CHECK(intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, offset, size, 0, 4,
		4096, 128 * 1024, (uint64)alderLakePitch * 1082,
		alderLakePitch));
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, offset, size, 0, 4,
		4096, 128 * 1024, (uint64)alderLakePitch * 1081,
		alderLakePitch));
	plane.stride = 4096;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 4096, offset, size, 0, 4,
		4096, 128 * 1024, (uint64)alderLakePitch * 1082,
		alderLakePitch));
	plane.stride = 2048;

	// Plane position is independent of the source-surface offset. The CPU
	// path only accepts the full-screen origin configured by this driver.
	plane.surface = base;
	plane.position = 1;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, offset, size, 0, 4,
		4096, 128 * 1024, (uint64)128 * 1024 * 1082, 128 * 1024));

	// A source offset that escapes the allocated linear surface is rejected.
	plane.position = 0;
	plane.offset = (1080u << 16);
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, plane.offset, size, 0, 4,
		4096, 128 * 1024, (uint64)128 * 1024 * 1082, 128 * 1024));

	// A legal starting address is insufficient if the fetched row crosses
	// the pitch boundary after applying the byte X offset.
	plane.offset = (2u << 16) | 32700u;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, plane.offset, size, 0, 4,
		4096, 128 * 1024, (uint64)128 * 1024 * 1082, 128 * 1024));

	// The final source row must fit even when the surface's first byte does.
	plane.offset = (3u << 16) | 4u;
	CHECK(!intel_gen12_scanout_is_valid(plane, enabled, tileMask, 3,
		formatMask, format32, base, 2048, plane.offset, size, 0, 4,
		4096, 128 * 1024, (uint64)128 * 1024 * 1082, 128 * 1024));


	// PCODE latency response decoding and i915 sanitization. These are
	// synthetic response dwords; this test performs no mailbox transaction.
	{
		uint32 latency[8] = {};
		const uint32 first = 0x1e140a00;
		const uint32 second = 0x463c3228;
		CHECK(intel_adlp_decode_wm_latencies(first, second, 8, 3,
			false, latency));
		CHECK(latency[0] == 0 && latency[1] == 10
			&& latency[2] == 20 && latency[3] == 30);
		CHECK(latency[4] == 40 && latency[5] == 50
			&& latency[6] == 60 && latency[7] == 70);

		CHECK(intel_adlp_decode_wm_latencies(first, second, 8, 3,
			true, latency));
		CHECK(latency[0] == 4 && latency[1] == 13);
		// Level 0 was zero, so the 3us read-latency adjustment applies
		// to all valid levels before the optional +1us level-0 workaround.
		CHECK(intel_adlp_decode_wm_latencies(first, second, 8, 3,
			false, latency));
		CHECK(latency[0] == 3 && latency[1] == 13
			&& latency[7] == 73);

		// ADL-P has six levels. The decoder must not write the two
		// unused bytes from response 1 past the caller's six-entry buffer.
		struct {
			uint32 values[6];
			uint32 canary[2];
		} adlpLatency = {{}, {0x13579bdf, 0x2468ace0}};
		CHECK(intel_adlp_decode_wm_latencies(first, second, 6, 3,
			false, adlpLatency.values));
		CHECK(adlpLatency.values[5] == 50);
		CHECK(adlpLatency.canary[0] == 0x13579bdf
			&& adlpLatency.canary[1] == 0x2468ace0);

		// A zero intermediate level truncates all higher levels. With
		// level 0 also zero, only level 0 receives read-latency padding.
		CHECK(intel_adlp_decode_wm_latencies(0x1e000a00, second,
			8, 3, false, latency));
		CHECK(latency[0] == 3 && latency[1] == 13
			&& latency[2] == 0 && latency[7] == 0);
		CHECK(!intel_adlp_decode_wm_latencies(first, second, 7, 3,
			false, latency));
		CHECK(!intel_adlp_decode_wm_latencies(first, second, 8, 0,
			false, latency));
		CHECK(!intel_adlp_decode_wm_latencies(first, second, 8, 3,
			false, NULL));
	}

	// Display IP 13 Method 1/Method 2 selection, using synthetic
	// caller-supplied timing and geometry. No ADL-P latency is assumed.
	{
		uint32 selected = 0;
		CHECK(intel_adlp_select_wm_method(148500000, 4, 20, 512,
			2200, 7680, 15u << 16, 15, false, 0, selected));
		// latency < line time selects Method 1, including the +1 block.
		uint64 expectedMethod1 = (((uint64)20 * 148500000 * 4 << 16)
			/ (1000 * 512)) + (1u << 16);
		CHECK(selected == expectedMethod1);

		CHECK(intel_adlp_select_wm_method(148500000, 4, 20, 512,
			2200, 7680, 15u << 16, 10, false, 0, selected));
		// latency >= line time selects Method 2.
		uint64 method2Lines = ((uint64)20 * 148500000
			+ (2200 * 1000 - 1)) / (2200 * 1000);
		CHECK(selected == method2Lines * (15u << 16));

		CHECK(intel_adlp_select_wm_method(148500000, 4, 20, 512,
			2200, 7680, 15u << 16, 15, true, 20u << 16,
			selected));
		CHECK(selected == 20u << 16);
		// Very narrow planes select Method 2 even when latency is below
		// line time, as required by the two narrow-plane tests.
		CHECK(intel_adlp_select_wm_method(100000, 1, 5, 512,
			1000, 100, 1u << 16, 10, false, 0, selected));
		CHECK(selected == 1u << 16);
		CHECK(!intel_adlp_select_wm_method(0, 4, 20, 512, 2200,
			7680, 15u << 16, 15, false, 0, selected));
		CHECK(!intel_adlp_select_wm_method(148500000, 4, 0, 512,
			2200, 7680, 15u << 16, 15, false, 0, selected));
	}

	// The tile scanline count is caller-derived; no arbitrary 128-line
	// ceiling is imposed by this arithmetic helper.
	{
		intel_adlp_wm_result result = {};
		CHECK(intel_adlp_compute_wm_result(1u << 16, 1u << 16,
			256, true, result));
		CHECK(!intel_adlp_compute_wm_result(1u << 16, 0,
			256, true, result));
	}

	// Display 13 PLANE_BUF_CFG uses a 12-bit start and inclusive end,
	// while the allocator's software ranges are end-exclusive.
	{
		uint32 encoded = 0xffffffff;
		CHECK(intel_adlp_encode_plane_ddb({0, 160}, encoded));
		CHECK(encoded == 0x009f0000);
		CHECK(intel_adlp_encode_plane_ddb({0x0fff, 0x1000}, encoded));
		CHECK(encoded == 0x0fff0fff);
		CHECK(intel_adlp_encode_plane_ddb({0, 0}, encoded));
		CHECK(encoded == 0);
		CHECK(!intel_adlp_encode_plane_ddb({4, 4}, encoded));
		CHECK(!intel_adlp_encode_plane_ddb({5, 4}, encoded));
		CHECK(!intel_adlp_encode_plane_ddb({0, 0x1001}, encoded));
		CHECK(!intel_adlp_encode_plane_ddb({0x1000, 0x1001}, encoded));
	}

	// Plane-level DDB partitioning: minima choose the highest achievable
	// watermark level; leftover blocks are distributed by relative data rate.
	{
		const uint32 minima[] = {
			20, 10, 5,  // level 0
			40, 20, 10, // level 1
			60, 30, 20  // level 2
		};
		const uint32 rates[] = {3, 2, 1};
		const uint32 cursorMinima[] = {8, 12, 16};
		intel_adlp_plane_ddb_entry planes[3] = {};
		intel_adlp_plane_ddb_entry cursor = {};
		uint32 level = 99;
		CHECK(intel_adlp_allocate_plane_ddb(100, 300, 16, 3,
			minima, rates, 3, cursorMinima, level, planes, cursor));
		CHECK(level == 2);
		CHECK(cursor.start == 284 && cursor.end == 300);
		CHECK(planes[0].start == 100 && planes[0].end > planes[0].start);
		CHECK(planes[0].end == planes[1].start);
		CHECK(planes[1].end == planes[2].start);
		CHECK(planes[2].end == cursor.start);
		CHECK(planes[0].end - planes[0].start >= 60);
		CHECK(planes[1].end - planes[1].start >= 30);
		CHECK(planes[2].end - planes[2].start >= 20);

		// Cursor minimum may reject a level even when plane minima fit.
		const uint32 tightCursor[] = {8, 12, 17};
		level = 99;
		CHECK(intel_adlp_allocate_plane_ddb(100, 300, 16, 3,
			minima, rates, 3, tightCursor, level, planes, cursor));
		CHECK(level == 1);

		const uint32 impossibleCursor[] = {17, 17, 17};
		CHECK(!intel_adlp_allocate_plane_ddb(100, 300, 16, 3,
			minima, rates, 3, impossibleCursor, level, planes, cursor));
		CHECK(!intel_adlp_allocate_plane_ddb(100, 300, 201, 3,
			minima, rates, 3, cursorMinima, level, planes, cursor));
		CHECK(!intel_adlp_allocate_plane_ddb(100, 300, 16, 3,
			minima, rates, 0, cursorMinima, level, planes, cursor));

		// With no relative data rate, retain only the required minima and
		// leave the unused DDB blocks unassigned.
		const uint32 noRates[] = {0, 0, 0};
		CHECK(intel_adlp_allocate_plane_ddb(100, 300, 16, 3,
			minima, noRates, 3, cursorMinima, level, planes, cursor));
		CHECK(level == 2);
		CHECK(planes[0].end - planes[0].start == 60);
		CHECK(planes[1].end - planes[1].start == 30);
		CHECK(planes[2].end - planes[2].start == 20);
	}


	// ADL-P cursor reservation and hardware SAGV watermark calculations.
	{
		uint32 allocation = 0;
		CHECK(intel_adlp_cursor_ddb_allocation(1, 0, allocation));
		CHECK(allocation == 32);
		CHECK(intel_adlp_cursor_ddb_allocation(2, 0, allocation));
		CHECK(allocation == 8);
		CHECK(intel_adlp_cursor_ddb_allocation(4, 19, allocation));
		CHECK(allocation == 19);
		CHECK(!intel_adlp_cursor_ddb_allocation(0, 8, allocation));
		CHECK(!intel_adlp_cursor_ddb_allocation(5, 8, allocation));

		intel_adlp_wm_result cursorWm = {};
		CHECK(intel_adlp_compute_cursor_wm(256, 148500, 10,
			64, 2200, 14, 16u << 16, cursorWm));
		CHECK(cursorWm.blocks > 0
			&& cursorWm.minimumDdbBlocks >= cursorWm.blocks);
		CHECK(!intel_adlp_compute_cursor_wm(0, 148500, 10,
			64, 2200, 14, 16u << 16, cursorWm));

		const uint32 cursorLatencies[] = {10, 20, 30, 40, 50, 60};
		CHECK(intel_adlp_compute_cursor_ddb_allocation(1, 256,
			148500, cursorLatencies, 6, 64, 2200, 14,
			16u << 16, allocation));
		CHECK(allocation >= 32);
		CHECK(intel_adlp_compute_cursor_ddb_allocation(2, 256,
			148500, cursorLatencies, 6, 64, 2200, 14,
			16u << 16, allocation));
		CHECK(allocation >= 8);
		const uint32 noCursorLatencies[] = {0, 0, 0, 0, 0, 0};
		CHECK(!intel_adlp_compute_cursor_ddb_allocation(1, 256,
			148500, noCursorLatencies, 6, 64, 2200, 14,
			16u << 16, allocation));

		uint32 sagvLatency = 0;
		CHECK(intel_adlp_sagv_latency(12, 18, sagvLatency));
		CHECK(sagvLatency == 30);
		CHECK(!intel_adlp_sagv_latency(0, 18, sagvLatency));
		CHECK(!intel_adlp_sagv_latency(12, 0, sagvLatency));
		CHECK(!intel_adlp_sagv_latency(UINT32_MAX, 1, sagvLatency));

		intel_adlp_wm_result sagvWm = {};
		uint32 transitionBlocks = 0;
		uint32 transitionMinimum = 0;
		CHECK(intel_adlp_compute_sagv_wm(10, 20, 148500,
			4, 64, 2200, 7680, 480u << 16, 14, false,
			sagvWm, transitionBlocks, transitionMinimum));
		CHECK(sagvWm.blocks > 0 && sagvWm.minimumDdbBlocks >= sagvWm.blocks);
		CHECK(transitionBlocks == 0 && transitionMinimum == 0);
		CHECK(intel_adlp_compute_sagv_wm(10, 20, 148500,
			4, 64, 2200, 7680, 480u << 16, 14, true,
			sagvWm, transitionBlocks, transitionMinimum));
		CHECK(transitionBlocks == sagvWm.blocks + 14);
		CHECK(transitionMinimum >= transitionBlocks + 1);
		CHECK(transitionMinimum >= sagvWm.minimumDdbBlocks);
		CHECK(!intel_adlp_compute_sagv_wm(10, 0, 148500,
			4, 64, 2200, 7680, 480u << 16, 14, false,
			sagvWm, transitionBlocks, transitionMinimum));
	}

	// Hardware SAGV WM0 must fit every allocated plane and the cursor. The
	// optional transition WM is disabled independently when any allocation
	// is too small; it must never be treated as a prerequisite for SAGV.
	{
		const intel_adlp_plane_ddb_entry planes[] = {
			{100, 200}, {200, 280}
		};
		const uint32 sagvMinimums[] = {70, 60};
		const uint32 transitionMinimums[] = {90, 50};
		intel_adlp_plane_ddb_entry cursor = {280, 300};
		bool sagv = false;
		bool transition = false;
		CHECK(intel_adlp_sagv_ddb_allocations_are_valid(2, planes,
			sagvMinimums, transitionMinimums, cursor, 12, 18,
			sagv, transition));
		CHECK(sagv && transition);

		const uint32 oversizedTransition[] = {101, 50};
		CHECK(intel_adlp_sagv_ddb_allocations_are_valid(2, planes,
			sagvMinimums, oversizedTransition, cursor, 12, 18,
			sagv, transition));
		CHECK(sagv && !transition);

		const uint32 oversizedSagv[] = {70, 81};
		CHECK(intel_adlp_sagv_ddb_allocations_are_valid(2, planes,
			oversizedSagv, transitionMinimums, cursor, 12, 18,
			sagv, transition));
		CHECK(!sagv && !transition);

		CHECK(intel_adlp_sagv_ddb_allocations_are_valid(2, planes,
			sagvMinimums, transitionMinimums, cursor, 21, 18,
			sagv, transition));
		CHECK(!sagv && !transition);
		CHECK(!intel_adlp_sagv_ddb_allocations_are_valid(0, planes,
			sagvMinimums, transitionMinimums, cursor, 12, 18,
			sagv, transition));
		const intel_adlp_plane_ddb_entry malformed[] = {
			{100, 100}, {200, 280}
		};
		// Invalid DDB ranges must be rejected even if the cursor alone
		// would already make SAGV ineligible.
		CHECK(!intel_adlp_sagv_ddb_allocations_are_valid(2, malformed,
			sagvMinimums, transitionMinimums, cursor, 21, 18,
			sagv, transition));
		const intel_adlp_plane_ddb_entry overlapping[] = {
			{100, 220}, {200, 280}
		};
		CHECK(!intel_adlp_sagv_ddb_allocations_are_valid(2, overlapping,
			sagvMinimums, transitionMinimums, cursor, 12, 18,
			sagv, transition));
		const intel_adlp_plane_ddb_entry cursorOverlap = {270, 300};
		CHECK(!intel_adlp_sagv_ddb_allocations_are_valid(2, planes,
			sagvMinimums, transitionMinimums, cursorOverlap, 12, 18,
			sagv, transition));

	}

	// Display 13 WM result calculation. The selected 16.16 result is an
	// input from the latency/method stage; this tests block/line/minimum math.
	{
		intel_adlp_wm_result wm = {};
		CHECK(intel_adlp_compute_wm_result(3u << 16, 2u << 16,
			4, false, wm));
		CHECK(wm.blocks == 4 && wm.lines == 2);
		CHECK(wm.minimumDdbBlocks == 6); // rounded result +1, 10% headroom, strict +1
		CHECK(intel_adlp_compute_wm_result((3u << 16) + 1,
			(2u << 16), 4, false, wm));
		CHECK(wm.lines == 2); // fractional result rounds to whole lines
		CHECK(intel_adlp_compute_wm_result(1, 3u << 16,
			4, false, wm));
		CHECK(wm.blocks == 3); // one complete line is larger than the selected result

		CHECK(intel_adlp_compute_wm_result(3u << 16, 2u << 16,
			4, false, wm));
		CHECK(wm.blocks == 4 && wm.lines == 2);
		CHECK(wm.minimumDdbBlocks == 6); // Display 13 has no Gen9 monotonic carry-forward

		CHECK(intel_adlp_compute_wm_result(5u << 16, 2u << 16,
			4, true, wm));
		CHECK(wm.lines == 3);
		CHECK(wm.blocks == 6); // Result Blocks excludes tile-expanded DDB minimum
		CHECK(wm.minimumDdbBlocks == 17); // tile minimum plus strict +1

		CHECK(!intel_adlp_compute_wm_result(1u << 16, 0,
			4, false, wm));
		CHECK(!intel_adlp_compute_wm_result(1u << 16, 1u << 16,
			4, false, wm));
		CHECK(!intel_adlp_compute_wm_result(1u << 16, 1u << 16,
			0, true, wm));
	}


	// ADL-P runtime minimum tracker-state-service field values are
	// 1 unjoined and 3 joined; do not confuse this with the init field.
	{
		CHECK(intel_adlp_min_tracker_state_service_value(false)
			== 0x00010000);
		CHECK(intel_adlp_min_tracker_state_service_value(true)
			== 0x00030000);
	}

	printf("Gen12+ scanout validation tests passed\n");
	return 0;
}
