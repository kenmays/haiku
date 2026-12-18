/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INTEL_GEN8PLUS_SCANOUT_VALIDATION_H
#define INTEL_GEN8PLUS_SCANOUT_VALIDATION_H

#include <SupportDefs.h>
#include <stddef.h>

// Read-only snapshot of a Broadwell/Skylake-family primary plane. Keeping
// validation separate from MMIO makes the CPU-rendering gate testable.
struct intel_gen8plus_scanout_plane {
	uint32 control;
	uint32 surface;
	uint32 stride;
	uint32 offset;
	uint32 size;
	uint32 position;
};

inline bool
intel_gen8plus_scanout_plane_is_valid(
	const intel_gen8plus_scanout_plane& plane, uint32 enabledMask,
	uint32 tiledMask, uint32 rotationMask, uint32 formatMask,
	uint32 expectedFormat, uint32 expectedSurface, uint32 expectedStride,
	uint32 expectedOffset, uint32 expectedSize, uint32 expectedPosition,
	uint32 bytesPerPixel, uint64 surfaceSize, uint32 pitch)
{
	if ((plane.control & enabledMask) == 0)
		return true;

	if (bytesPerPixel == 0 || pitch == 0
		|| (plane.control & tiledMask) != 0
		|| (plane.control & rotationMask) != 0
		|| (plane.control & formatMask) != expectedFormat
		|| plane.surface != expectedSurface
		|| plane.stride != expectedStride
		|| plane.offset != expectedOffset
		|| (expectedSize != 0 && plane.size != expectedSize)
		|| (expectedSize != 0 && plane.position != expectedPosition))
		return false;

	uint32 x = plane.offset & 0x1fff;
	uint32 y = (plane.offset >> 16) & 0x1fff;
	uint64 xBytes = (uint64)x * bytesPerPixel;
	if (xBytes >= pitch || (uint64)y * pitch + xBytes >= surfaceSize)
		return false;

	// When the programmed image size is known, validate the complete fetch
	// rectangle. A valid top-left address alone does not prove that the
	// final pixel of each row or the final row remains in the CPU mapping.
	if (expectedSize != 0) {
		uint32 width = (plane.size & 0x1fff) + 1;
		uint32 height = ((plane.size >> 16) & 0x1fff) + 1;
		uint64 rowBytes = (uint64)width * bytesPerPixel;
		if (rowBytes > pitch - xBytes)
			return false;

		uint64 lastRow = ((uint64)y + height - 1) * pitch;
		if (lastRow > surfaceSize || xBytes > surfaceSize - lastRow
			|| rowBytes > surfaceSize - lastRow - xBytes)
			return false;
	}

	return true;
}

inline bool
intel_gen8plus_scanout_is_valid(
	const intel_gen8plus_scanout_plane* planes, uint32 planeCount,
	uint32 enabledMask, uint32 tiledMask, uint32 rotationMask,
	uint32 formatMask, uint32 expectedFormat, uint32 expectedSurface,
	uint32 expectedStride, uint32 expectedOffset, uint32 expectedSize,
	uint32 expectedPosition, uint32 bytesPerPixel, uint64 surfaceSize,
	uint32 pitch)
{
	if (planes == NULL || planeCount == 0 || bytesPerPixel == 0
		|| surfaceSize == 0 || pitch == 0)
		return false;

	bool foundActivePlane = false;
	for (uint32 i = 0; i < planeCount; i++) {
		if ((planes[i].control & enabledMask) != 0)
			foundActivePlane = true;
		if (!intel_gen8plus_scanout_plane_is_valid(planes[i], enabledMask,
				tiledMask, rotationMask, formatMask, expectedFormat,
				expectedSurface, expectedStride, expectedOffset, expectedSize,
				expectedPosition, bytesPerPixel, surfaceSize, pitch))
			return false;
	}
	return foundActivePlane;
}

#endif // INTEL_GEN8PLUS_SCANOUT_VALIDATION_H
