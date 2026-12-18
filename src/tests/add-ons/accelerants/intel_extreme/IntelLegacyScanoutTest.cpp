/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "intel_legacy_scanout_validation.h"

#include <stdio.h>


static int32 sFailures = 0;

#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


int
main()
{
	CHECK("Gen4 WC aperture with flush page admitted",
		intel_gen4_cpu_aperture_is_valid(true, true));
	CHECK("Gen4 default-cache aperture rejected",
		!intel_gen4_cpu_aperture_is_valid(false, true));
	CHECK("Gen4 WC aperture without flush page rejected",
		!intel_gen4_cpu_aperture_is_valid(true, false));
	CHECK("Gen4 missing both prerequisites rejected",
		!intel_gen4_cpu_aperture_is_valid(false, false));

	CHECK("Gen4 128 KB-aligned surface base admitted",
		intel_legacy_scanout_surface_layout_is_valid(true, false,
			4096, 128 * 1024));
	CHECK("Gen4 misaligned surface base rejected",
		!intel_legacy_scanout_surface_layout_is_valid(true, false,
			4096, 128 * 1024 + B_PAGE_SIZE));
	CHECK("Iron Lake maximum 32 KB stride admitted",
		intel_legacy_scanout_surface_layout_is_valid(false, true,
			32 * 1024, B_PAGE_SIZE));
	CHECK("Iron Lake stride above 32 KB rejected",
		!intel_legacy_scanout_surface_layout_is_valid(false, true,
			32 * 1024 + 64, B_PAGE_SIZE));
	CHECK("Iron Lake non-64-byte stride rejected",
		!intel_legacy_scanout_surface_layout_is_valid(false, true,
			4097, B_PAGE_SIZE));
	CHECK("Iron Lake unaligned surface base rejected",
		!intel_legacy_scanout_surface_layout_is_valid(false, true,
			4096, B_PAGE_SIZE + 1));

	CHECK("Iron Lake desktop admitted only with Intel PTE authority",
		intel_ironlake_cpu_aperture_is_valid(true, true, true, true));
	CHECK("Iron Lake desktop rejected without Intel PTE authority",
		!intel_ironlake_cpu_aperture_is_valid(true, true, true, false));
	CHECK("Iron Lake mobile remains excluded",
		!intel_ironlake_cpu_aperture_is_valid(false, true, true, true));
	CHECK("Iron Lake cached aperture rejected",
		!intel_ironlake_cpu_aperture_is_valid(true, false, true, true));
	CHECK("Iron Lake missing flush page rejected",
		!intel_ironlake_cpu_aperture_is_valid(true, true, false, true));

	const uint32 kEnabled = 1UL << 31;
	const uint32 kTileMask = 7UL << 10;
	const uint32 kFormatMask = 15UL << 26;
	const uint32 kRGB32 = 6UL << 26;
	const uint32 kSurface = 0x01000000;
	const uint32 kStride = 4096;
	const uint32 kWidth = 1024;
	const uint32 kHeight = 768;
	const uint32 kX = 16;
	const uint32 kY = 8;
	const uint32 kDisplayWidth = 800;
	const uint32 kDisplayHeight = 600;
	const uint32 kOffset = kY * kStride + kX * 4;
	const uint64 kSurfaceSize = (uint64)kStride * kHeight;

	intel_legacy_scanout_plane planes[2] = {};
	for (uint32 i = 0; i < 2; i++) {
		planes[i].control = kEnabled | kRGB32;
		planes[i].surface = kSurface;
		planes[i].stride = kStride;
		planes[i].linear_offset = kOffset;
	}

#define VALID() intel_legacy_scanout_is_valid(planes, 2, kEnabled, \
	kTileMask, kFormatMask, kRGB32, kSurface, kStride, kOffset, 4, \
	kWidth, kHeight, kX, kY, kDisplayWidth, kDisplayHeight, kSurfaceSize)

	CHECK("two active linear planes", VALID());
	CHECK("Gen4 linear stride accepts 64-byte aligned pitch",
		intel_legacy_linear_stride_is_valid(kStride));
	CHECK("Gen4 linear stride rejects unaligned pitch",
		!intel_legacy_linear_stride_is_valid(kStride + 1));
	CHECK("Gen4 linear stride rejects zero pitch",
		!intel_legacy_linear_stride_is_valid(0));

	planes[0].control |= 1UL << 14;
	planes[1].control |= 1UL << 14;
	CHECK("Iron Lake active planes require trickle feed",
		intel_ironlake_scanout_trickle_feed_is_valid(planes, 2,
			kEnabled, 1UL << 14));
	planes[1].control = 0;
	CHECK("inactive Iron Lake plane does not require trickle feed",
		intel_ironlake_scanout_trickle_feed_is_valid(planes, 2,
			kEnabled, 1UL << 14));
	planes[1].control = kEnabled | kRGB32;
	planes[1].control &= ~(1UL << 14);
	CHECK("active Iron Lake plane without trickle feed rejected",
		!intel_ironlake_scanout_trickle_feed_is_valid(planes, 2,
			kEnabled, 1UL << 14));
	planes[1].control = 0;
	CHECK("inactive secondary plane ignored", VALID());
	planes[0].control |= 1UL << 10;
	CHECK("tiled plane rejected", !VALID());
	planes[0].control = kEnabled | (5UL << 26);
	CHECK("wrong pixel format rejected", !VALID());
	planes[0].control = kEnabled | kRGB32;
	planes[0].surface += 4096;
	CHECK("wrong surface base rejected", !VALID());
	planes[0].surface = kSurface;
	planes[0].stride += 64;
	CHECK("wrong stride rejected", !VALID());
	planes[0].stride = kStride;
	planes[0].linear_offset++;
	CHECK("wrong linear offset rejected", !VALID());
	planes[0].linear_offset = kOffset;
	CHECK("pitch overrun rejected", !intel_legacy_scanout_is_valid(planes,
		2, kEnabled, kTileMask, kFormatMask, kRGB32, kSurface, kStride,
		kOffset, 4, 2048, kHeight, 900, kY, 200, kDisplayHeight,
		kSurfaceSize));
	CHECK("last fetched row outside allocation rejected",
		!intel_legacy_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kFormatMask, kRGB32, kSurface, kStride, kOffset, 4,
			kWidth, kHeight, kX, 700, kDisplayWidth, 60,
			(uint64)kStride * 750));
	CHECK("virtual width overflow rejected",
		!intel_legacy_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kFormatMask, kRGB32, kSurface, kStride, kOffset, 4,
			kWidth, kHeight, 900, kY, 200, kDisplayHeight, kSurfaceSize));
	planes[0].control = 0;
	CHECK("at least one active plane required", !VALID());

	if (sFailures != 0) {
		printf("%" B_PRId32 " legacy scanout test(s) failed\n", sFailures);
		return 1;
	}
	printf("Intel legacy scanout tests passed\n");
	return 0;
}
