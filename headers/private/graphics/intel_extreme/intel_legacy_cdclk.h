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

#endif /* INTEL_LEGACY_CDCLK_H */
