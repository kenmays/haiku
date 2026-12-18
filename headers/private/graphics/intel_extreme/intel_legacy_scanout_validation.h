/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INTEL_LEGACY_SCANOUT_VALIDATION_H
#define INTEL_LEGACY_SCANOUT_VALIDATION_H

#include <SupportDefs.h>


struct intel_legacy_scanout_plane {
	uint32 control;
	uint32 surface;
	uint32 stride;
	uint32 linear_offset;
};


// Iron Lake requires Trickle_Feed_Enable (DSPxCNTR bit 14) to be one.
// Check only active primary planes; inactive pipes may have stale register
// contents and do not issue primary-plane scanout fetches.
inline bool
intel_ironlake_scanout_trickle_feed_is_valid(
	const intel_legacy_scanout_plane* planes, uint32 planeCount,
	uint32 enabledMask, uint32 trickleFeedMask)
{
	if (planes == 0 || planeCount == 0 || trickleFeedMask == 0)
		return false;

	bool foundActivePlane = false;
	for (uint32 i = 0; i < planeCount; i++) {
		if ((planes[i].control & enabledMask) == 0)
			continue;

		foundActivePlane = true;
		if ((planes[i].control & trickleFeedMask) == 0)
			return false;
	}

	return foundActivePlane;
}


// Gen4 CPU raster requires both a WC aperture mapping and the chipset
// flush-page operation. Keep the two independent hardware prerequisites in
// one pure predicate so the admission matrix can be exhaustively tested.
inline bool
intel_gen4_cpu_aperture_is_valid(bool isWriteCombining, bool hasGttFlushPage)
{
	return isWriteCombining && hasGttFlushPage;
}


// Iron Lake CPU raster remains fail-closed until Intel's global SNBT PTE
// definition is available and the PTE policy is qualified. An uncached CPU
// aperture and chipset flush page alone do not establish safe translation.
// Mobile additionally requires VT-d-aware GPU-idle-before-unbind ordering.
inline bool
intel_ironlake_cpu_aperture_is_valid(bool isDesktop, bool isUncached,
	bool hasGttFlushPage, bool hasAuthoritativePtePolicy)
{
	return isDesktop && isUncached && hasGttFlushPage
		&& hasAuthoritativePtePolicy;
}



// Validate the generation-specific surface constraints shared by the
// Gen4 965/G45 and Gen5 Iron Lake CPU scanout paths. Keep these checks pure
// so alignment and pitch boundaries can be exercised without MMIO.
inline bool
intel_legacy_scanout_surface_layout_is_valid(bool isGen4Display,
	bool isIronLake, uint32 stride, uint32 surfaceBase)
{
	if (isIronLake && (stride == 0 || stride > 32 * 1024
			|| (stride & 63) != 0 || (surfaceBase & (B_PAGE_SIZE - 1)) != 0)) {
		return false;
	}

	if (isGen4Display && (surfaceBase & ((128 * 1024) - 1)) != 0)
		return false;

	return true;
}


// The 965/G35/G45 display PRM requires linear primary-plane strides to be
// 64-byte aligned. Keep this independent of register state for direct tests.
inline bool
intel_legacy_linear_stride_is_valid(uint32 stride)
{
	return stride != 0 && (stride & 63) == 0;
}


// Validate the complete primary-plane fetch for the pre-Gen8 surface +
// linear-offset register model. This is deliberately a pure helper so its
// arithmetic and register assumptions can be tested without MMIO.
inline bool
intel_legacy_scanout_is_valid(const intel_legacy_scanout_plane* planes,
	uint32 planeCount, uint32 enabledMask, uint32 tileModeMask,
	uint32 formatMask, uint32 expectedFormat, uint32 expectedSurface,
	uint32 expectedStride, uint32 expectedOffset, uint32 bytesPerPixel,
	uint32 virtualWidth, uint32 virtualHeight, uint32 displayX,
	uint32 displayY, uint32 displayWidth, uint32 displayHeight,
	uint64 surfaceSize)
{
	if (planes == 0 || planeCount == 0 || bytesPerPixel == 0
				|| !intel_legacy_linear_stride_is_valid(expectedStride)
		|| virtualWidth == 0 || virtualHeight == 0
		|| displayWidth == 0 || displayHeight == 0 || surfaceSize == 0
		|| displayX > virtualWidth || displayWidth > virtualWidth - displayX
		|| displayY > virtualHeight || displayHeight > virtualHeight - displayY)
		return false;

	uint64 xBytes = (uint64)displayX * bytesPerPixel;
	uint64 rowBytes = (uint64)displayWidth * bytesPerPixel;
	if (xBytes > expectedStride || rowBytes > expectedStride - xBytes)
		return false;

	uint64 lastRow = (uint64)(displayY + displayHeight - 1) * expectedStride;
	if (lastRow > surfaceSize || xBytes > surfaceSize - lastRow
		|| rowBytes > surfaceSize - lastRow - xBytes)
		return false;

	bool foundActivePlane = false;
	for (uint32 i = 0; i < planeCount; i++) {
		const intel_legacy_scanout_plane& plane = planes[i];
		if ((plane.control & enabledMask) == 0)
			continue;

		foundActivePlane = true;
		if ((plane.control & tileModeMask) != 0
			|| (plane.control & formatMask) != expectedFormat
			|| plane.surface != expectedSurface
			|| plane.stride != expectedStride
			|| plane.linear_offset != expectedOffset)
			return false;
	}

	return foundActivePlane;
}


#endif // INTEL_LEGACY_SCANOUT_VALIDATION_H
