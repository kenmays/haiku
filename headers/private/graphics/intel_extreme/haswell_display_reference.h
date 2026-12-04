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
