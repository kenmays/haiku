/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure Valleyview/Cherryview CCK clock decoding helpers.
 */
#ifndef INTEL_VLV_CCK_CLOCK_H
#define INTEL_VLV_CCK_CLOCK_H


#include <SupportDefs.h>
#include <stddef.h>


#define INTEL_VLV_CCK_FUSE_HPLL_FREQ_MASK 0x3
#define INTEL_VLV_CCK_FREQUENCY_VALUES 0x1f
#define INTEL_VLV_CCK_FREQUENCY_STATUS (0x1f << 8)
#define INTEL_VLV_CCK_FREQUENCY_STATUS_SHIFT 8


/*
 * Decode the display HRAW clock from a stable CCK register snapshot.
 *
 * The HPLL fuse selector maps to 800, 1600, 2000, or 2400 MHz. CCK clocks
 * are derived as round(2 * HPLL / (divider + 1)). The status divider must
 * match the programmed divider; a mismatch means a clock transition may
 * still be in progress, so callers must retry rather than publish a clock.
 *
 * The output is in Hz and is left untouched on failure.
 */
static inline bool
intel_vlv_cck_hraw_clock(uint32 fuseValue, uint32 clockControlValue,
	uint32* _clockHz)
{
	static const uint32 kHpllHz[] = {
		800000000, 1600000000, 2000000000, 2400000000U
	};

	if (_clockHz == NULL)
		return false;

	if (fuseValue == 0xffffffff || clockControlValue == 0xffffffff)
		return false;

	const uint32 hpllSelector = fuseValue
		& INTEL_VLV_CCK_FUSE_HPLL_FREQ_MASK;
	const uint32 divider = clockControlValue
		& INTEL_VLV_CCK_FREQUENCY_VALUES;
	const uint32 statusDivider = (clockControlValue
		& INTEL_VLV_CCK_FREQUENCY_STATUS)
		>> INTEL_VLV_CCK_FREQUENCY_STATUS_SHIFT;

	if (statusDivider != divider)
		return false;

	const uint64 numerator = (uint64)kHpllHz[hpllSelector] * 2;
	const uint64 denominator = (uint64)divider + 1;
	const uint64 clockHz = (numerator + denominator / 2) / denominator;
	if (clockHz == 0 || clockHz > 0xffffffffULL)
		return false;

	*_clockHz = (uint32)clockHz;
	return true;
}


#endif /* INTEL_VLV_CCK_CLOCK_H */
