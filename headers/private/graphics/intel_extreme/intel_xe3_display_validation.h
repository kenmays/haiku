/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INTEL_XE3_DISPLAY_VALIDATION_H
#define INTEL_XE3_DISPLAY_VALIDATION_H

#include <SupportDefs.h>

// Intel display IP versions use hundredths: 30.00 => 3000, 30.02 => 3002.
// Panther Lake uses Xe3-LPD 30.00; Wildcat Lake uses 30.02.
#define INTEL_XE3_PTL_DISPLAY_VERSION 3000
#define INTEL_XE3_WCL_DISPLAY_VERSION 3002

// Intel Bspec 68861 / upstream i915 intel_cdclk.c:
// display 30.02 has a 480 MHz maximum CDCLK; display 30.00 retains
// the 691.2 MHz maximum. Values are in kHz.
inline uint32
intel_xe3_max_cdclk_khz(uint32 displayVersion)
{
	switch (displayVersion) {
		case INTEL_XE3_PTL_DISPLAY_VERSION:
			return 691200;
		case INTEL_XE3_WCL_DISPLAY_VERSION:
			return 480000;
		default:
			return 0;
	}
}


inline bool
intel_xe3_cdclk_is_valid(uint32 displayVersion, uint32 cdclkKHz)
{
	uint32 maximum = intel_xe3_max_cdclk_khz(displayVersion);
	return maximum != 0 && cdclkKHz != 0 && cdclkKHz <= maximum;
}


// Intel Bspec 68859 / upstream i915 xe3lpd_3002_sa_info.
// This profile is specific to Wildcat Lake display 30.02; do not reuse it
// for Panther Lake display 30.00 or infer it for future Xe3 display versions.
inline bool
intel_xe3_wcl_bandwidth_profile_is_valid(uint32 displayVersion,
	uint32 deburst, uint32 deprogbwlimitGBps, uint32 displayRtids,
	uint32 derating)
{
	return displayVersion == INTEL_XE3_WCL_DISPLAY_VERSION
		&& deburst == 32
		&& deprogbwlimitGBps == 22
		&& displayRtids == 256
		&& derating == 10;
}


// Intel's Wildcat Lake display enablement identifies C10 PHY on ports A and
// B; Panther Lake's C10 mapping is port A only. Port indices are A=0, B=1.
// This is a topology validator, not a complete PHY initialization sequence.
inline bool
intel_xe3_c10_phy_port_is_supported(uint32 displayVersion, uint32 portIndex)
{
	if (displayVersion == INTEL_XE3_PTL_DISPLAY_VERSION)
		return portIndex == 0;
	if (displayVersion == INTEL_XE3_WCL_DISPLAY_VERSION)
		return portIndex <= 1;
	return false;
}


// Intel Bspec 74286 / upstream drm/i915 WCL display corrections:
// Wildcat Lake exposes one scaler per pipe. Keep this validator WCL-specific;
// do not assume the same scaler topology for Panther Lake.
inline bool
intel_xe3_wcl_scaler_count_is_valid(uint32 displayVersion, uint32 scalerCount)
{
	return displayVersion == INTEL_XE3_WCL_DISPLAY_VERSION
		&& scalerCount == 1;
}


// Intel Bspec 74286 / upstream drm/i915 WCL display corrections:
// pipe joining is not supported on Wildcat Lake. Unknown display versions
// are not admitted by this WCL-specific capability check.
inline bool
intel_xe3_wcl_pipe_joiner_configuration_is_valid(uint32 displayVersion,
	bool usesPipeJoiner)
{
	return displayVersion == INTEL_XE3_WCL_DISPLAY_VERSION
		&& !usesPipeJoiner;
}

#endif // INTEL_XE3_DISPLAY_VALIDATION_H
