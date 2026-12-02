/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure shared-state transition rules for Haswell sprite ownership.
 */

#ifndef INTEL_HASWELL_SPRITE_LIFECYCLE_H
#define INTEL_HASWELL_SPRITE_LIFECYCLE_H

#include "intel_extreme.h"


/*
 * These helpers describe the lock-protected lifecycle protocol. They do not
 * acquire the lock themselves: all shared-state transitions must be made
 * while intel_shared_info::accelerant_lock is held.
 */
static inline bool
haswell_sprite_can_reserve(uint32 state)
{
	return state == HASWELL_SPRITE_DISABLED;
}


static inline bool
haswell_sprite_begin_allocation(uint32& state)
{
	if (!haswell_sprite_can_reserve(state))
		return false;

	state = HASWELL_SPRITE_ALLOCATING;
	return true;
}


static inline bool
haswell_sprite_begin_programming(uint32& state)
{
	if (state != HASWELL_SPRITE_ALLOCATING)
		return false;

	state = HASWELL_SPRITE_PROGRAMMING;
	return true;
}


/*
 * Allocation failure is recoverable only before any MMIO programming.
 * Once hardware may have observed a surface address, preserve ownership and
 * pin the allocation until a verified disable transaction retires it.
 */
static inline bool
haswell_sprite_abort_allocation(uint32& state, bool allocationOwned,
	bool allocationReleased)
{
	if (state != HASWELL_SPRITE_ALLOCATING
		|| (allocationOwned && !allocationReleased)) {
		return false;
	}

	state = HASWELL_SPRITE_DISABLED;
	return true;
}


static inline bool
haswell_sprite_fail_programming(uint32& state, bool hardwareTouched,
	bool allocationOwned, bool allocationReleased)
{
	if (state != HASWELL_SPRITE_PROGRAMMING)
		return false;

	state = hardwareTouched || (allocationOwned && !allocationReleased)
		? HASWELL_SPRITE_PINNED : HASWELL_SPRITE_DISABLED;
	return true;
}


static inline bool
haswell_sprite_publish_active(uint32& state)
{
	if (state != HASWELL_SPRITE_PROGRAMMING)
		return false;

	state = HASWELL_SPRITE_ACTIVE;
	return true;
}


static inline bool
haswell_sprite_can_retire(uint32 state)
{
	return state == HASWELL_SPRITE_ACTIVE
		|| state == HASWELL_SPRITE_DISABLING
		|| state == HASWELL_SPRITE_PINNED;
}

#endif // INTEL_HASWELL_SPRITE_LIFECYCLE_H
