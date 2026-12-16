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
 * These helpers only manipulate/decode register values. Runtime acquisition
 * and state polling are performed by the Haswell sprite lifecycle code; the
 * caller must retain the driver request for as long as display hardware needs
 * the global well.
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


/*
 * Build a driver request update without disturbing requests for other power
 * wells. The request bit is writable; the adjacent state bit is read-only.
 * Callers must poll haswell_display_power_well_is_enabled() after writing.
 */
static inline uint32
haswell_display_power_well_request_value(uint32 currentValue)
{
	return currentValue
		| HSW_PWR_WELL_CTL_REQ(HASWELL_DISPLAY_POWER_WELL_INDEX);
}


/*
 * Clear only this driver's request. The well may remain powered by BIOS,
 * KVMR, or DEBUG requests, so a cleared driver request does not imply that
 * the state bit will become zero.
 */
static inline uint32
haswell_display_power_well_release_value(uint32 currentValue)
{
	return currentValue
		& ~HSW_PWR_WELL_CTL_REQ(HASWELL_DISPLAY_POWER_WELL_INDEX);
}


static inline bool
haswell_display_power_well_driver_request_is_set(uint32 powerWellCtl2)
{
	return haswell_display_power_well_is_requested_by_driver(powerWellCtl2);
}


static inline bool
haswell_display_power_well_can_access(uint32 powerWellCtl2)
{
	return haswell_display_power_well_is_enabled(powerWellCtl2);
}



/*
 * The driver may drop its global display-well request only after every pipe
 * has stopped fetching and no legacy sprite allocation can be scanned out.
 * Other requesters may keep the state bit asserted after our request clears.
 */
static inline bool
haswell_display_power_well_can_release(bool driverRequested,
	bool allPipesDisabled, bool noSpriteFetchReferences)
{
	return driverRequested && allPipesDisabled && noSpriteFetchReferences;
}

#endif // INTEL_HASWELL_POWER_WELL_H
