/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_watermark.h"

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
	haswell_sprite_watermark watermark = {};

	CHECK("reject zero pixel rate",
		haswell_compute_sprite_watermark(0, 2200, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero horizontal total",
		haswell_compute_sprite_watermark(148500, 0, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero source width",
		haswell_compute_sprite_watermark(148500, 2200, 0, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero bytes per pixel",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 0, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero memory latency",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 4, 0,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);

	CHECK("reject overflowing intermediate arithmetic",
		haswell_compute_sprite_watermark(0xffffffffU, 0xffffffffU,
			0xffffffffU, 0xffffffffU, 0xffffffffU, watermark)
			== HASWELL_WATERMARK_OVERFLOW);

	// Intel Volume 11b Method 1 example: 108 MHz, 4 Bpp, 7.5 us.
	CHECK("calculate Intel Method 1 example",
		haswell_compute_sprite_watermark(108000, 2200, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_OK
			&& watermark.method1 == 53);

	// Intel Volume 11b Method 2 example: 640 px, 4 Bpp, 12.5 us line,
	// 1.7 us latency. Pixel rate 64 MHz and htotal 800 produce 12.5 us.
	CHECK("calculate Intel Method 2 example",
		haswell_compute_sprite_watermark(64000, 800, 640, 4, 17,
			watermark) == HASWELL_WATERMARK_OK
			&& watermark.method2 == 42);

	CHECK("select lesser sprite method",
		watermark.selected == (watermark.method1 < watermark.method2
			? watermark.method1 : watermark.method2));

	// At 148.5 MHz, 4 Bpp and 25.5 us the Method 1 result exceeds 127.
	CHECK("reject unsupported WM_PIPE watermark without clamping",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 4, 255,
			watermark) == HASWELL_WATERMARK_OK
			&& !haswell_sprite_watermark_fits_pipe(watermark));

	if (sFailures != 0) {
		printf("%ld Haswell watermark test(s) failed\n", (long)sFailures);
		return 1;
	}

	printf("Haswell sprite watermark tests passed\n");
	return 0;
}
