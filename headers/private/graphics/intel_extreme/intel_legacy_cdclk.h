/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Read-only legacy Intel display core clock strap decoders.
 */
#ifndef INTEL_LEGACY_CDCLK_H
#define INTEL_LEGACY_CDCLK_H

#include <SupportDefs.h>


static inline bool
intel_i915gm_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	if ((gcfgc & (1 << 7)) != 0)
		clockKHz = 133333;
	else if ((gcfgc & (7 << 4)) == (4 << 4))
		clockKHz = 333333;
	else
		clockKHz = 190000;

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_i945gm_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	if ((gcfgc & (1 << 7)) != 0)
		clockKHz = 133333;
	else if ((gcfgc & (7 << 4)) == (4 << 4))
		clockKHz = 320000;
	else
		clockKHz = 200000;

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_pineview_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	switch (gcfgc & (7 << 4)) {
		case (0 << 4):
			clockKHz = 266667;
			break;
		case (1 << 4):
			clockKHz = 333333;
			break;
		case (2 << 4):
			clockKHz = 444444;
			break;
		case (5 << 4):
			clockKHz = 200000;
			break;
		case (6 << 4):
			clockKHz = 133333;
			break;
		case (7 << 4):
			clockKHz = 166667;
			break;
		default:
			return false;
	}

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_i830_cdclk(uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	*_clockKHz = 133333;
	return true;
}


static inline bool
intel_i965gm_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	static const uint8 div3200[] = {16, 10, 8};
	static const uint8 div4000[] = {20, 12, 10};
	static const uint8 div5333[] = {24, 16, 14};
	const uint8* dividers = NULL;

	switch (hpllVcoKHz) {
		case 3200000:
			dividers = div3200;
			break;
		case 4000000:
			dividers = div4000;
			break;
		case 5333333:
			dividers = div5333;
			break;
		default:
			return false;
	}

	uint32 selector = ((gcfgc >> 8) & 0x1f);
	if (selector == 0 || selector > 3)
		return false;

	uint32 divider = dividers[selector - 1];
	*_clockKHz = (hpllVcoKHz + divider / 2) / divider;
	return true;
}


static inline bool
intel_g33_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	static const uint8 div3200[] = {12, 10, 8, 7, 5, 16};
	static const uint8 div4000[] = {14, 12, 10, 8, 6, 20};
	static const uint8 div4800[] = {20, 14, 12, 10, 8, 24};
	static const uint8 div5333[] = {20, 16, 12, 12, 8, 28};
	const uint8* dividers = NULL;

	switch (hpllVcoKHz) {
		case 3200000:
			dividers = div3200;
			break;
		case 4000000:
			dividers = div4000;
			break;
		case 4800000:
			dividers = div4800;
			break;
		case 5333333:
			dividers = div5333;
			break;
		default:
			return false;
	}

	uint32 selector = (gcfgc >> 4) & 0x7;
	if (selector >= 6)
		return false;

	uint32 divider = dividers[selector];
	*_clockKHz = (hpllVcoKHz + divider / 2) / divider;
	return true;
}


static inline bool
intel_gm45_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	switch (hpllVcoKHz) {
		case 2666667:
		case 4000000:
		case 5333333:
			clockKHz = (gcfgc & (1 << 12)) != 0 ? 333333 : 222222;
			break;
		case 3200000:
			clockKHz = (gcfgc & (1 << 12)) != 0 ? 320000 : 228571;
			break;
		default:
			return false;
	}

	*_clockKHz = clockKHz;
	return true;
}


#endif /* INTEL_LEGACY_CDCLK_H */
