/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "intel_extreme.h"
#include "intel_xe3_display_validation.h"

#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #expr); \
	return 1; \
} } while (0)

int
main()
{
	// Xe3 platforms share graphics generation but have distinct display IP.
	DeviceType pantherLake(INTEL_MODEL_XE3);
	DeviceType wildcatLake(INTEL_MODEL_XE3_WCL);
	DeviceType tigerLake(INTEL_MODEL_TGLM);
	CHECK(pantherLake.IsXe3());
	CHECK(wildcatLake.IsXe3());
	CHECK(pantherLake.Generation() == 15);
	CHECK(wildcatLake.Generation() == 15);
	CHECK(pantherLake.DisplayIPVersion() == 3000);
	CHECK(wildcatLake.DisplayIPVersion() == 3002);
	CHECK(tigerLake.DisplayIPVersion() == 0);
	CHECK(pantherLake.InGroup(INTEL_GROUP_XE3));
	CHECK(wildcatLake.InGroup(INTEL_GROUP_XE3_WCL));
	CHECK(!pantherLake.InGroup(INTEL_GROUP_XE3_WCL));
	CHECK(!wildcatLake.InGroup(INTEL_GROUP_XE3));

	CHECK(intel_xe3_max_cdclk_khz(INTEL_XE3_PTL_DISPLAY_VERSION) == 691200);
	CHECK(intel_xe3_max_cdclk_khz(INTEL_XE3_WCL_DISPLAY_VERSION) == 480000);
	CHECK(intel_xe3_max_cdclk_khz(3001) == 0);
	CHECK(intel_xe3_cdclk_is_valid(INTEL_XE3_PTL_DISPLAY_VERSION, 691200));
	CHECK(intel_xe3_cdclk_is_valid(INTEL_XE3_PTL_DISPLAY_VERSION, 480000));
	CHECK(!intel_xe3_cdclk_is_valid(INTEL_XE3_PTL_DISPLAY_VERSION, 691201));
	CHECK(intel_xe3_cdclk_is_valid(INTEL_XE3_WCL_DISPLAY_VERSION, 480000));
	CHECK(!intel_xe3_cdclk_is_valid(INTEL_XE3_WCL_DISPLAY_VERSION, 480001));
	CHECK(!intel_xe3_cdclk_is_valid(INTEL_XE3_WCL_DISPLAY_VERSION, 0));
	CHECK(!intel_xe3_cdclk_is_valid(3001, 300000));

	// Bspec 68859 Wildcat Lake system-agent bandwidth profile.
	CHECK(intel_xe3_wcl_bandwidth_profile_is_valid(3002, 32, 22, 256, 10));
	CHECK(!intel_xe3_wcl_bandwidth_profile_is_valid(3000, 32, 22, 256, 10));
	CHECK(!intel_xe3_wcl_bandwidth_profile_is_valid(3002, 31, 22, 256, 10));
	CHECK(!intel_xe3_wcl_bandwidth_profile_is_valid(3002, 32, 21, 256, 10));
	CHECK(!intel_xe3_wcl_bandwidth_profile_is_valid(3002, 32, 22, 255, 10));
	CHECK(!intel_xe3_wcl_bandwidth_profile_is_valid(3002, 32, 22, 256, 9));

	// Wildcat Lake has one scaler per pipe and does not support pipe joining.
	CHECK(intel_xe3_wcl_scaler_count_is_valid(3002, 1));
	CHECK(!intel_xe3_wcl_scaler_count_is_valid(3002, 0));
	CHECK(!intel_xe3_wcl_scaler_count_is_valid(3002, 2));
	CHECK(!intel_xe3_wcl_scaler_count_is_valid(3000, 1));
	CHECK(!intel_xe3_wcl_scaler_count_is_valid(3001, 1));
	CHECK(intel_xe3_wcl_pipe_joiner_configuration_is_valid(3002, false));
	CHECK(!intel_xe3_wcl_pipe_joiner_configuration_is_valid(3002, true));
	CHECK(!intel_xe3_wcl_pipe_joiner_configuration_is_valid(3000, false));
	CHECK(!intel_xe3_wcl_pipe_joiner_configuration_is_valid(3001, false));

	// C10 topology differs between Panther Lake and Wildcat Lake.
	CHECK(intel_xe3_c10_phy_port_is_supported(3000, 0));
	CHECK(!intel_xe3_c10_phy_port_is_supported(3000, 1));
	CHECK(intel_xe3_c10_phy_port_is_supported(3002, 0));
	CHECK(intel_xe3_c10_phy_port_is_supported(3002, 1));
	CHECK(!intel_xe3_c10_phy_port_is_supported(3002, 2));
	CHECK(!intel_xe3_c10_phy_port_is_supported(3001, 0));

	printf("Xe3 display validation tests passed\n");
	return 0;
}
