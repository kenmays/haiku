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
			&& registers.position == 0x0088 && registers.fbcControl == 0x00a0
			&& registers.live == 0x00ac);
	CHECK("pipe B cursor register bank",
		haswell_cursor_get_registers(HASWELL_CURSOR_PIPE_B, registers)
			&& registers.control == 0x1080 && registers.base == 0x1084
			&& registers.position == 0x1088 && registers.fbcControl == 0x10a0
			&& registers.live == 0x10ac);
	CHECK("pipe C cursor register bank",
		haswell_cursor_get_registers(HASWELL_CURSOR_PIPE_C, registers)
			&& registers.control == 0x2080 && registers.base == 0x2084
			&& registers.position == 0x2088 && registers.fbcControl == 0x20a0
			&& registers.live == 0x20ac);
	CHECK("reject unsupported pipe D",
		!haswell_cursor_get_registers(4, registers));

	uint32_t position = 0;
	CHECK("Haswell 64x64 AND/INVERT cursor control includes gamma and pipe CSC",
		HASWELL_CURSOR_CONTROL(HASWELL_CURSOR_MODE_64_AND_INVERT)
			== 0x05000007);
	CHECK("Haswell 128x128 AND/INVERT cursor control",
		HASWELL_CURSOR_CONTROL(HASWELL_CURSOR_MODE_128_AND_INVERT)
			== 0x05000002);
	CHECK("Haswell 256x256 AND/INVERT cursor control",
		HASWELL_CURSOR_CONTROL(HASWELL_CURSOR_MODE_256_AND_INVERT)
			== 0x05000003);
	CHECK("Haswell 64x64 ARGB cursor control includes gamma and pipe CSC",
		HASWELL_CURSOR_CONTROL_ARGB(HASWELL_CURSOR_MODE_64_ARGB)
			== 0x05000027);
	CHECK("Haswell 128x128 ARGB cursor control",
		HASWELL_CURSOR_CONTROL_ARGB(HASWELL_CURSOR_MODE_128_ARGB)
			== 0x05000022);
	CHECK("Haswell 256x256 ARGB cursor control",
		HASWELL_CURSOR_CONTROL_ARGB(HASWELL_CURSOR_MODE_256_ARGB)
			== 0x05000023);
	CHECK("select cursor mode at size boundaries",
		haswell_cursor_mode_for_size(64, 64) == HASWELL_CURSOR_MODE_64_ARGB
			&& haswell_cursor_mode_for_size(65, 64)
				== HASWELL_CURSOR_MODE_128_ARGB
			&& haswell_cursor_mode_for_size(128, 128)
				== HASWELL_CURSOR_MODE_128_ARGB
			&& haswell_cursor_mode_for_size(129, 128)
				== HASWELL_CURSOR_MODE_256_ARGB
			&& haswell_cursor_mode_for_size(256, 256)
				== HASWELL_CURSOR_MODE_256_ARGB
			&& haswell_cursor_mode_for_size(257, 1) == 0);
	CHECK("native AND/INVERT cursor mode selection",
		haswell_cursor_and_invert_mode_for_size(64, 64)
			== HASWELL_CURSOR_MODE_64_AND_INVERT
			&& haswell_cursor_and_invert_mode_for_size(65, 64)
			== HASWELL_CURSOR_MODE_128_AND_INVERT
			&& haswell_cursor_and_invert_mode_for_size(129, 128)
			== HASWELL_CURSOR_MODE_256_AND_INVERT);
	CHECK("decode cursor mode to square hardware size",
		haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_64_ARGB) == 64
			&& haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_128_ARGB) == 128
			&& haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_256_ARGB) == 256
			&& haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_64_AND_INVERT) == 64
			&& haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_128_AND_INVERT) == 128
			&& haswell_cursor_size_for_mode(HASWELL_CURSOR_MODE_256_AND_INVERT) == 256
			&& haswell_cursor_size_for_mode(0) == 0);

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
		haswell_cursor_intersects_display(100, 100, 0, 0, 64, 64,
			1920, 1080));
	CHECK("cursor may be partially clipped at top-left",
		haswell_cursor_intersects_display(10, 10, 20, 20, 64, 64, 1920, 1080));
	CHECK("cursor fully left of display is hidden",
		!haswell_cursor_intersects_display(0, 100, 64, 0, 64, 64, 1920, 1080));
	CHECK("cursor fully below display is hidden",
		!haswell_cursor_intersects_display(100, 1080, 0, 0, 64, 64, 1920, 1080));
	CHECK("reject cursor spanning both horizontal edges",
		!haswell_cursor_intersects_display(10, 10, 20, 0, 64, 64, 32, 1080));
	CHECK("128x128 cursor clipping uses selected hardware extent",
		haswell_cursor_intersects_display(100, 100, 0, 0, 128, 128,
			1920, 1080));
	CHECK("256x256 cursor clipping uses selected hardware extent",
		haswell_cursor_intersects_display(100, 100, 0, 0, 256, 256,
			1920, 1080));
	CHECK("rectangular cursor clips at its reduced bottom edge",
		haswell_cursor_intersects_display(100, 1075, 0, 0, 64, 8,
			1920, 1080));
	CHECK("rectangular cursor below reduced bottom edge is hidden",
		!haswell_cursor_intersects_display(100, 1080, 0, 0, 64, 8,
			1920, 1080));
	CHECK("reject cursor height greater than hardware width",
		!haswell_cursor_intersects_display(100, 100, 0, 0, 64, 65,
			1920, 1080));
	CHECK("reject unsupported cursor clipping extent",
		!haswell_cursor_intersects_display(100, 100, 0, 0, 96, 96,
			1920, 1080));

	const uint8_t littleRGBA[4] = {0x33, 0x22, 0x11, 0x44};
	const uint8_t bigRGBA[4] = {0x44, 0x11, 0x22, 0x33};
	const uint8_t littleRGB[4] = {0x33, 0x22, 0x11, 0x00};
	const uint8_t bigRGB[4] = {0x00, 0x11, 0x22, 0x33};
	const uint8_t transparentRGBA[4] = {0x33, 0x22, 0x11, 0x00};
	CHECK("convert little-endian B_RGBA32 to ARGB word",
		haswell_cursor_convert_pixel(littleRGBA, false, true)
			== 0x4405090e);
	CHECK("convert big-endian B_RGBA32_BIG to ARGB word",
		haswell_cursor_convert_pixel(bigRGBA, true, true)
			== 0x4405090e);
	CHECK("force opaque alpha for B_RGB32",
		haswell_cursor_convert_pixel(littleRGB, false, false)
			== 0xff112233);
	CHECK("force opaque alpha for B_RGB32_BIG",
		haswell_cursor_convert_pixel(bigRGB, true, false)
			== 0xff112233);
	CHECK("zero RGB when bitmap alpha is fully transparent",
		haswell_cursor_convert_pixel(transparentRGBA, false, true) == 0);

	CHECK("transparent AND=1 XOR=0 pixel",
		haswell_cursor_mask_to_and_invert(true, false) == 0x00000000);
	CHECK("black AND=0 XOR=0 pixel",
		haswell_cursor_mask_to_and_invert(false, false) == 0xff000000);
	CHECK("white AND=0 XOR=1 pixel",
		haswell_cursor_mask_to_and_invert(false, true) == 0xffffffff);
	CHECK("native AND=1 XOR=1 destination invert pixel",
		haswell_cursor_mask_to_and_invert(true, true) == 0x01000000);

	uint32_t fbcControl = 0;
	uint32_t effectiveHeight = 0;
	CHECK("square cursor does not require size reduction",
		haswell_cursor_get_fbc_control(HASWELL_CURSOR_MODE_64_ARGB,
			64, fbcControl, effectiveHeight)
			&& fbcControl == 0 && effectiveHeight == 64);
	CHECK("rectangular cursor programs FBC reduced height",
		haswell_cursor_get_fbc_control(HASWELL_CURSOR_MODE_128_ARGB,
			48, fbcControl, effectiveHeight)
			&& fbcControl == (HASWELL_CURSOR_FBC_ENABLE | 47)
			&& effectiveHeight == 48);
	CHECK("FBC height enforces eight-line minimum",
		haswell_cursor_get_fbc_control(HASWELL_CURSOR_MODE_64_ARGB,
			1, fbcControl, effectiveHeight)
			&& fbcControl == (HASWELL_CURSOR_FBC_ENABLE | 7)
			&& effectiveHeight == 8);
	CHECK("reject FBC height larger than cursor width",
		!haswell_cursor_get_fbc_control(HASWELL_CURSOR_MODE_64_ARGB,
			65, fbcControl, effectiveHeight));

	uint32_t surfaceOffset = 0;
	CHECK("avoid zero cursor base when aperture allocation starts at zero",
		haswell_cursor_align_surface_offset(0,
			HASWELL_CURSOR_ALLOCATION_BYTES + HASWELL_CURSOR_ALIGNMENT,
			surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("align aperture-relative cursor surface",
		haswell_cursor_align_surface_offset(0x1234,
			HASWELL_CURSOR_ALLOCATION_BYTES + HASWELL_CURSOR_ALIGNMENT,
			surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("align page-offset cursor surface",
		haswell_cursor_align_surface_offset(0xf000,
			HASWELL_CURSOR_ALLOCATION_BYTES + HASWELL_CURSOR_ALIGNMENT,
			surfaceOffset)
			&& surfaceOffset == 0x10000);
	CHECK("reject alignment arithmetic overflow",
		!haswell_cursor_align_surface_offset(UINT64_MAX,
			HASWELL_CURSOR_ALLOCATION_BYTES + HASWELL_CURSOR_ALIGNMENT,
			surfaceOffset));
	CHECK("reject insufficient suballocation padding",
		!haswell_cursor_align_surface_offset(0x1234,
			HASWELL_CURSOR_ALLOCATION_BYTES - 1, surfaceOffset));

	CHECK("accept 64KiB-aligned maximum cursor plus two guard PTEs",
		haswell_cursor_validate_surface(0x12340000,
			HASWELL_CURSOR_ALLOCATION_BYTES));
	CHECK("reject cursor surface not 64KiB aligned",
		!haswell_cursor_validate_surface(0x12341000,
			HASWELL_CURSOR_ALLOCATION_BYTES));
	CHECK("reject surface without two guard PTEs",
		!haswell_cursor_validate_surface(0x12340000,
			HASWELL_CURSOR_ALLOCATION_BYTES - 1));
	CHECK("reject address above 32-bit graphics address space",
		!haswell_cursor_validate_surface(0x100000000ULL,
			HASWELL_CURSOR_ALLOCATION_BYTES));

	if (sFailures != 0) {
		printf("%d Haswell cursor test(s) failed\n", sFailures);
		return 1;
	}
	printf("All Haswell cursor helper tests passed.\n");
	return 0;
}
