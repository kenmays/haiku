/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INTEL_LINEAR_SCANOUT_VALIDATION_H
#define INTEL_LINEAR_SCANOUT_VALIDATION_H

#include <SupportDefs.h>
#include <stddef.h>


// Register snapshot for one primary display plane. Keep this validator free
// of MMIO so ValleyView's two-pipe scanout contract can be regression-tested.
struct intel_linear_scanout_plane {
	uint32 control;
	uint32 surface;
	uint32 stride;
	uint32 linear_offset;
};


inline bool
intel_linear_scanout_plane_is_valid(
	const intel_linear_scanout_plane& plane, uint32 enabledMask,
	uint32 tileModeMask, uint32 expectedSurface, uint32 expectedStride,
	uint32 bytesPerPixel, uint64 surfaceSize)
{
	if ((plane.control & enabledMask) == 0)
		return true;

	return bytesPerPixel != 0
		&& (plane.control & tileModeMask) == 0
		&& plane.surface == expectedSurface
		&& plane.stride == expectedStride
		&& (plane.linear_offset % bytesPerPixel) == 0
		&& (uint64)plane.linear_offset < surfaceSize;
}


inline bool
intel_linear_scanout_is_valid(const intel_linear_scanout_plane* planes,
	uint32 planeCount, uint32 enabledMask, uint32 tileModeMask,
	uint32 expectedSurface, uint32 expectedStride, uint32 bytesPerPixel,
	uint64 surfaceSize)
{
	if (planes == NULL || planeCount == 0 || bytesPerPixel == 0
		|| surfaceSize == 0)
		return false;

	bool foundActivePlane = false;
	for (uint32 i = 0; i < planeCount; i++) {
		if ((planes[i].control & enabledMask) != 0)
			foundActivePlane = true;
		if (!intel_linear_scanout_plane_is_valid(planes[i], enabledMask,
				tileModeMask, expectedSurface, expectedStride,
				bytesPerPixel, surfaceSize)) {
			return false;
		}
	}

	return foundActivePlane;
}


#endif // INTEL_LINEAR_SCANOUT_VALIDATION_H
