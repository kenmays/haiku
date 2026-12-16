/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_cpu_raster.h"

#include <stdio.h>
#include <string.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


static haswell_blt_surface
make_i830_surface(uint32 bitsPerPixel, uint32 width, uint32 height,
	uint32 pitch, uint32 apertureOffset)
{
	haswell_blt_surface surface;
	surface.bits_per_pixel = bitsPerPixel;
	surface.virtual_width = width;
	surface.virtual_height = height;
	surface.pitch = pitch;
	surface.frame_buffer_offset = apertureOffset;
	surface.graphics_memory_size = apertureOffset + pitch * height;
	return surface;
}


int
main()
{
	// i830M framebuffers are allocated from the legacy GMADR/GTT aperture.
	// Exercise realistic page-aligned aperture offsets and 64-byte pitches
	// without relying on GPU BLT command alignment or command submission.
	const uint32 apertureOffset = 0x00100000;
	const uint32 width = 640;
	const uint32 height = 32;

	static uint8 pixels8[640 * height + 0x00100000];
	memset(pixels8, 0, sizeof(pixels8));
	haswell_blt_surface surface8 = make_i830_surface(8, width, height,
		640, apertureOffset);
	CHECK("i830 8-bit linear surface is valid",
		haswell_cpu_surface_is_valid(surface8));
	CHECK("i830 8-bit fill",
		haswell_cpu_fill_rect(surface8, pixels8 + apertureOffset, 1, 4, 2, 19, 7,
			0xa6, false));
	CHECK("i830 8-bit fill respects aperture offset",
		pixels8[apertureOffset + 2 * 640 + 4] == 0xa6);
	CHECK("i830 8-bit fill leaves bytes before surface untouched",
		pixels8[apertureOffset - 1] == 0);
	CHECK("i830 8-bit invert",
		haswell_cpu_fill_rect(surface8, pixels8 + apertureOffset, 1, 4, 2, 19, 7,
			0, true));
	CHECK("i830 8-bit invert result",
		pixels8[apertureOffset + 2 * 640 + 4] == 0x59);
	CHECK("i830 one-row span fill",
		haswell_cpu_fill_rect(surface8, pixels8 + apertureOffset, 1, 22, 9, 30, 9,
			0x3c, false));
	CHECK("i830 span fill writes the complete span",
		pixels8[apertureOffset + 9 * 640 + 22] == 0x3c
			&& pixels8[apertureOffset + 9 * 640 + 30] == 0x3c);

	static uint16 pixels16[640 * height + apertureOffset / 2];
	memset(pixels16, 0, sizeof(pixels16));
	haswell_blt_surface surface16 = make_i830_surface(16, width, height,
		1280, apertureOffset);
	CHECK("i830 16-bit linear surface is valid",
		haswell_cpu_surface_is_valid(surface16));
	CHECK("i830 16-bit fill",
		haswell_cpu_fill_rect(surface16, (uint8*)pixels16 + apertureOffset, 2,
			2, 1, 17, 5, 0x5aa5, false));
	CHECK("i830 16-bit fill writes complete pixels",
		pixels16[apertureOffset / 2 + 640 + 2] == 0x5aa5);

	static uint32 pixels32[640 * height + apertureOffset / 4];
	memset(pixels32, 0, sizeof(pixels32));
	haswell_blt_surface surface32 = make_i830_surface(32, width, height,
		2560, apertureOffset);
	CHECK("i830 32-bit linear surface is valid",
		haswell_cpu_surface_is_valid(surface32));
	CHECK("i830 32-bit fill",
		haswell_cpu_fill_rect(surface32, (uint8*)pixels32 + apertureOffset, 4,
			0, 0, 3, 1, 0x12345678, false));
	CHECK("i830 32-bit fill writes complete pixels",
		pixels32[apertureOffset / 4] == 0x12345678
			&& pixels32[apertureOffset / 4 + 7] == 0x12345678);

	// The source and destination overlap, as they commonly do during window
	// movement. The implementation must preserve original source bytes.
	for (uint32 i = 0; i < 32; i++)
		pixels8[apertureOffset + i] = (uint8)i;
	CHECK("i830 rightward overlapping screen blit",
		haswell_cpu_blit_rect(surface8, pixels8 + apertureOffset, 1,
			0, 0, 2, 0, 15, 0));
	CHECK("i830 overlapping blit has memmove semantics",
		pixels8[apertureOffset] == 0
			&& pixels8[apertureOffset + 1] == 1
			&& pixels8[apertureOffset + 2] == 0
			&& pixels8[apertureOffset + 17] == 15);

	// Invalid pitch, misaligned aperture offset, and a surface extending
	// past the mapped aperture must all fail closed.
	haswell_blt_surface invalid = surface16;
	invalid.pitch = 1281;
	CHECK("reject i830 16-bit pitch not divisible by pixel size",
		!haswell_cpu_surface_is_valid(invalid));
	invalid = surface16;
	invalid.frame_buffer_offset++;
	CHECK("reject unaligned i830 framebuffer offset",
		!haswell_cpu_surface_is_valid(invalid));
	invalid = surface32;
	invalid.graphics_memory_size--;
	CHECK("reject i830 surface extending beyond aperture",
		!haswell_cpu_surface_is_valid(invalid));

	if (sFailures != 0) {
		printf("%ld i830 CPU raster test(s) failed\n", (long)sFailures);
		return 1;
	}

	printf("i830 CPU raster tests passed\n");
	return 0;
}
