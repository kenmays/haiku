/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Haswell display power-well state decoding.
 */

#ifndef INTEL_HASWELL_POWER_WELL_H
#define INTEL_HASWELL_POWER_WELL_H

#include "intel_extreme.h"


/*
 * HSW_PWR_WELL_CTL2 is the driver's request/status register. The global
 * display power well uses power-well index 15; the state bit is the even
 * bit in its request/state pair (bit 30).
 *
 * This helper only decodes state. It does not acquire or hold a power-well
 * request, so callers must ensure their display lifetime keeps the well on.
 */
static inline bool
haswell_display_power_well_is_enabled(uint32 powerWellCtl2)
{
	return (powerWellCtl2
		& HSW_PWR_WELL_CTL_STATE(HASWELL_DISPLAY_POWER_WELL_INDEX)) != 0;
}


static inline bool
haswell_display_power_well_is_requested_by_driver(uint32 powerWellCtl2)
{
	return (powerWellCtl2
		& HSW_PWR_WELL_CTL_REQ(HASWELL_DISPLAY_POWER_WELL_INDEX)) != 0;
}

#endif // INTEL_HASWELL_POWER_WELL_H
