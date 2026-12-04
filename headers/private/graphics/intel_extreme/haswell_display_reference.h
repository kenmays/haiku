/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_DISPLAY_REFERENCE_H
#define HASWELL_DISPLAY_REFERENCE_H

#include <SupportDefs.h>


// A kernel allocation may be freed only when no display engine owns it.
inline bool
haswell_display_reference_can_free(uint32 references)
{
	return references == 0;
}


// A dead owner cannot submit new display pins. Existing pins remain valid
// until their corresponding display transactions prove retirement.
inline bool
haswell_display_reference_can_acquire(bool ownerExited)
{
	return !ownerExited;
}


inline bool
haswell_display_reference_owner_can_change(bool ownerExited, int32 ownerTeam,
	int32 currentTeam)
{
	return !ownerExited && ownerTeam == currentTeam;
}


inline bool
haswell_display_reference_owner_can_reclaim(bool ownerExited,
	uint32 references)
{
	return ownerExited && references == 0;
}


inline bool
haswell_display_reference_acquire(uint32& references)
{
	if (references == 0xffffffffUL)
		return false;
	references++;
	return true;
}


inline bool
haswell_display_reference_release(uint32& references)
{
	if (references == 0)
		return false;
	references--;
	return true;
}


#endif // HASWELL_DISPLAY_REFERENCE_H
