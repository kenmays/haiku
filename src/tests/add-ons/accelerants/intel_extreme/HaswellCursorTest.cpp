/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_cursor.h"

#include <stdio.h>

static int sFailures = 0;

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
	haswell_cursor_registers registers = {};
	CHECK("pipe A cursor register bank",
		haswell_cursor_get_registers(HASWELL_CURSOR_PIPE_A, registers)
			&& registers.control == 0x0080 && registers.base == 0x0084
			&& registers.position == 0x0088 && registers.live == 0x00ac);
	CHECK("pipe B cursor register bank",
		haswell_cursor_get_registers(HASWELL_CURSOR_PIPE_B, registers)
			&& registers.control == 0x1080 && registers.base == 0x1084
			&& registers.position == 0x1088 && registers.live == 0x10ac);
	CHECK("pipe C cursor register bank",
		haswell_cursor_get_registers(HASWELL_CURSOR_PIPE_C, registers)
			&& registers.control == 0x2080 && registers.base == 0x2084
			&& registers.position == 0x2088 && registers.live == 0x20ac);
	CHECK("reject unsupported pipe D",
		!haswell_cursor_get_registers(4, registers));

	uint32_t position = 0;
	CHECK("Haswell ARGB cursor control includes gamma and pipe CSC",
		HASWELL_CURSOR_CONTROL_ARGB == 0x05000027);

	CHECK("independent positive X and Y hotspot offsets",
		haswell_cursor_encode_position(100, 80, 5, 9, position)
			&& position == ((71u << 16) | 95u));
	CHECK("independent negative X and Y hotspot offsets",
		haswell_cursor_encode_position(2, 3, 5, 9, position)
			&& position == (HASWELL_CURSOR_Y_SIGN | (6u << 16)
				| HASWELL_CURSOR_X_SIGN | 3u));
	CHECK("zero position",
		haswell_cursor_encode_position(0, 0, 0, 0, position)
			&& position == 0);
	CHECK("encode maximum Haswell X and Y coordinates",
		haswell_cursor_encode_position(8191, 4095, 0, 0, position)
			&& position == ((4095u << 16) | 8191u));
	CHECK("reject Y coordinate outside encoded range",
		!haswell_cursor_encode_position(0, 4096, 0, 0, position));
	CHECK("reject coordinate outside encoded range",
		!haswell_cursor_encode_position(8192, 0, 0, 0, position));

	CHECK("cursor intersects display at normal position",
		haswell_cursor_intersects_display(100, 100, 0, 0, 1920, 1080));
	CHECK("cursor may be partially clipped at top-left",
		haswell_cursor_intersects_display(10, 10, 20, 20, 1920, 1080));
	CHECK("cursor fully left of display is hidden",
		!haswell_cursor_intersects_display(0, 100, 64, 0, 1920, 1080));
	CHECK("cursor fully below display is hidden",
		!haswell_cursor_intersects_display(100, 1080, 0, 0, 1920, 1080));
	CHECK("reject cursor spanning both horizontal edges",
		!haswell_cursor_intersects_display(10, 10, 20, 0, 32, 1080));

	const uint8_t littleRGBA[4] = {0x33, 0x22, 0x11, 0x44};
	const uint8_t bigRGBA[4] = {0x44, 0x11, 0x22, 0x33};
	const uint8_t littleRGB[4] = {0x33, 0x22, 0x11, 0x00};
	const uint8_t bigRGB[4] = {0x00, 0x11, 0x22, 0x33};
	const uint8_t transparentRGBA[4] = {0x33, 0x22, 0x11, 0x00};
	CHECK("convert little-endian B_RGBA32 to ARGB word",
		haswell_cursor_convert_pixel(littleRGBA, false, true)
			== 0x44112233);
	CHECK("convert big-endian B_RGBA32_BIG to ARGB word",
		haswell_cursor_convert_pixel(bigRGBA, true, true)
			== 0x44112233);
	CHECK("force opaque alpha for B_RGB32",
		haswell_cursor_convert_pixel(littleRGB, false, false)
			== 0xff112233);
	CHECK("force opaque alpha for B_RGB32_BIG",
		haswell_cursor_convert_pixel(bigRGB, true, false)
			== 0xff112233);
	CHECK("zero RGB when bitmap alpha is fully transparent",
		haswell_cursor_convert_pixel(transparentRGBA, false, true) == 0);

	CHECK("transparent AND=1 XOR=0 pixel",
		haswell_cursor_mask_to_argb(true, false) == 0x00000000);
	CHECK("black AND=0 XOR=0 pixel",
		haswell_cursor_mask_to_argb(false, false) == 0xff000000);
	CHECK("white AND=0 XOR=1 pixel",
		haswell_cursor_mask_to_argb(false, true) == 0xffffffff);
	CHECK("invert fallback AND=1 XOR=1 pixel",
		haswell_cursor_mask_to_argb(true, true) == 0xffffffff);

	uint32_t surfaceOffset = 0;
	CHECK("avoid zero cursor base when aperture allocation starts at zero",
		haswell_cursor_align_surface_offset(0, 88 * 1024, surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("align aperture-relative cursor surface",
		haswell_cursor_align_surface_offset(0x1234, 88 * 1024, surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("align page-offset cursor surface",
		haswell_cursor_align_surface_offset(0xf000, 88 * 1024, surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("reject alignment arithmetic overflow",
		!haswell_cursor_align_surface_offset(UINT64_MAX, 88 * 1024,
			surfaceOffset));
	CHECK("reject insufficient suballocation padding",
		!haswell_cursor_align_surface_offset(0x1234, 80 * 1024,
			surfaceOffset));

	CHECK("accept 64KiB-aligned cursor plus two guard PTEs",
		haswell_cursor_validate_surface(0x12340000, 24576));
	CHECK("reject cursor surface not 64KiB aligned",
		!haswell_cursor_validate_surface(0x12341000, 24576));
	CHECK("reject surface without two guard PTEs",
		!haswell_cursor_validate_surface(0x12340000, 24575));
	CHECK("reject address above 32-bit graphics address space",
		!haswell_cursor_validate_surface(0x100000000ULL, 24576));

	if (sFailures != 0) {
		printf("%d Haswell cursor test(s) failed\n", sFailures);
		return 1;
	}
	printf("All Haswell cursor helper tests passed.\n");
	return 0;
}
