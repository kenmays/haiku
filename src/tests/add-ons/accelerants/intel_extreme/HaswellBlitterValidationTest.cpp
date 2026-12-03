/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_blt_validation.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


static haswell_blt_surface
make_surface(uint32 pitch)
{
	haswell_blt_surface surface;
	surface.bits_per_pixel = 32;
	surface.virtual_width = 1920;
	surface.virtual_height = 1080;
	surface.pitch = pitch;
	surface.frame_buffer_offset = 0x1000;
	surface.graphics_memory_size = surface.frame_buffer_offset
		+ pitch * surface.virtual_height;
	return surface;
}


int
main()
{
	haswell_blt_surface surface = make_surface(7680);

	CHECK("valid 1080p RGB32 surface",
		haswell_blt_surface_is_valid(surface));
	CHECK("valid last-pixel rectangle",
		haswell_blt_rectangle_is_valid(surface, 0, 0, 1919, 1079));
	CHECK("reject rectangle beyond virtual width",
		!haswell_blt_rectangle_is_valid(surface, 0, 0, 1920, 100));
	CHECK("reject inverted rectangle",
		!haswell_blt_rectangle_is_valid(surface, 20, 10, 19, 30));
	CHECK("reject rectangle beyond virtual height",
		!haswell_blt_rectangle_is_valid(surface, 0, 0, 10, 1080));

	CHECK("valid non-overlapping copy",
		haswell_blt_copy_is_valid(surface, 0, 0, 100, 100, 49, 49));
	CHECK("valid overlapping copy with 64-byte pitch",
		haswell_blt_copy_is_valid(surface, 0, 0, 1, 1, 49, 49));

	// Haswell XY_SRC_COPY_BLT selects the safe access corner in hardware.
	// Exercise all eight relative overlap directions accepted by the
	// validator; physical direction behavior is covered by the IGP test.
	CHECK("overlap destination right",
		haswell_blt_copy_is_valid(surface, 100, 100, 101, 100, 49, 49));
	CHECK("overlap destination left",
		haswell_blt_copy_is_valid(surface, 100, 100, 99, 100, 49, 49));
	CHECK("overlap destination below",
		haswell_blt_copy_is_valid(surface, 100, 100, 100, 101, 49, 49));
	CHECK("overlap destination above",
		haswell_blt_copy_is_valid(surface, 100, 100, 100, 99, 49, 49));
	CHECK("overlap destination below-right",
		haswell_blt_copy_is_valid(surface, 100, 100, 101, 101, 49, 49));
	CHECK("overlap destination below-left",
		haswell_blt_copy_is_valid(surface, 100, 100, 99, 101, 49, 49));
	CHECK("overlap destination above-right",
		haswell_blt_copy_is_valid(surface, 100, 100, 101, 99, 49, 49));
	CHECK("overlap destination above-left",
		haswell_blt_copy_is_valid(surface, 100, 100, 99, 99, 49, 49));

	surface.pitch = 7684;
	surface.graphics_memory_size = surface.frame_buffer_offset
		+ surface.pitch * surface.virtual_height;
	CHECK("dword-aligned non-64-byte pitch remains valid",
		haswell_blt_surface_is_valid(surface));
	CHECK("non-overlapping copy permits non-64-byte pitch",
		haswell_blt_copy_is_valid(surface, 0, 0, 100, 100, 49, 49));
	CHECK("overlapping copy rejects non-64-byte pitch",
		!haswell_blt_copy_is_valid(surface, 0, 0, 1, 1, 49, 49));

	surface = make_surface(7680);
	surface.bits_per_pixel = 15;
	CHECK("reject unsupported 15bpp surface",
		!haswell_blt_surface_is_valid(surface));

	surface = make_surface(7676);
	CHECK("reject pitch smaller than visible RGB32 row",
		!haswell_blt_surface_is_valid(surface));

	surface = make_surface(7682);
	CHECK("reject pitch not dword aligned",
		!haswell_blt_surface_is_valid(surface));

	surface = make_surface(32772);
	CHECK("reject pitch beyond 32KiB",
		!haswell_blt_surface_is_valid(surface));

	surface = make_surface(7680);
	surface.graphics_memory_size--;
	CHECK("reject framebuffer extent beyond aperture",
		!haswell_blt_surface_is_valid(surface));

	surface = make_surface(7680);
	CHECK("reject copy source outside virtual framebuffer",
		!haswell_blt_copy_is_valid(surface, 1919, 0, 0, 0, 1, 0));
	CHECK("reject copy destination outside virtual framebuffer",
		!haswell_blt_copy_is_valid(surface, 0, 0, 1919, 0, 1, 0));

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell BLT validation test(s) failed\n",
			sFailures);
		return 1;
	}

	printf("Haswell BLT validation tests passed\n");
	return 0;
}
