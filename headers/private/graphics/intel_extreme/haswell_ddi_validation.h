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
		|| link_clock_khz == 0 || link_clock_khz > 810000) {
		return false;
	}

	uint64 required = (uint64)pixel_clock_khz * bits_per_pixel;
	uint64 available = (uint64)lanes * link_clock_khz * 8;
	return required <= available;
}


#endif // HASWELL_DDI_VALIDATION_H
