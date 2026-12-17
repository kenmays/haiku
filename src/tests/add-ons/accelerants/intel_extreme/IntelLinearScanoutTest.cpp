/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "intel_linear_scanout_validation.h"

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
	const uint32 kEnabled = 1 << 31;
	const uint32 kTileMask = 3 << 10;
	const uint32 kSurface = 0x01000000;
	const uint32 kStride = 4096;
	const uint64 kSurfaceSize = (uint64)kStride * 1080;

	// ValleyView has two primary display planes, A and B.
	intel_linear_scanout_plane planes[2];
	planes[0].control = kEnabled;
	planes[0].surface = kSurface;
	planes[0].stride = kStride;
	planes[0].linear_offset = 0;
	planes[1].control = kEnabled;
	planes[1].surface = kSurface;
	planes[1].stride = kStride;
	planes[1].linear_offset = 64;
	CHECK("two active VLV primary planes share valid linear surface",
		intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));

	planes[1].control = 0;
	CHECK("inactive second VLV plane does not block CPU scanout",
		intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	CHECK("at least one primary plane must be active",
		!intel_linear_scanout_is_valid(planes + 1, 1, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));

	planes[1].control = kEnabled | (1 << 10);
	planes[1].surface = kSurface;
	planes[1].stride = kStride;
	planes[1].linear_offset = 0;
	CHECK("reject tiled active primary plane",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	planes[1].control = kEnabled;
	planes[1].surface = kSurface + 4096;
	CHECK("reject different surface base",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	planes[1].surface = kSurface;
	planes[1].stride = kStride + 64;
	CHECK("reject different pitch",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	planes[1].stride = kStride;
	planes[1].linear_offset = 3;
	CHECK("reject misaligned linear byte offset",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	planes[1].linear_offset = (uint32)kSurfaceSize;
	CHECK("reject linear offset outside framebuffer",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));
	CHECK("reject zero bytes per pixel",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 0, kSurfaceSize));
	CHECK("reject empty surface",
		!intel_linear_scanout_is_valid(planes, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, 0));
	CHECK("reject missing plane array",
		!intel_linear_scanout_is_valid(NULL, 2, kEnabled, kTileMask,
			kSurface, kStride, 4, kSurfaceSize));

	if (sFailures != 0) {
		printf("%" B_PRId32 " Intel linear scanout test(s) failed\n",
			sFailures);
		return 1;
	}

	printf("Intel linear scanout tests passed\n");
	return 0;
}
