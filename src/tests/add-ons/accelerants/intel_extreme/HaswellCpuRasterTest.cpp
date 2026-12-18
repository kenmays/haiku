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
make_surface(uint32 bitsPerPixel, uint32 width, uint32 height, uint32 pitch)
{
	haswell_blt_surface surface;
	surface.bits_per_pixel = bitsPerPixel;
	surface.virtual_width = width;
	surface.virtual_height = height;
	surface.pitch = pitch;
	surface.frame_buffer_offset = 0;
	surface.graphics_memory_size = pitch * height;
	return surface;
}


int
main()
{
	uint8 pixels[8 * 4];
	for (uint32 y = 0; y < 4; y++) {
		for (uint32 x = 0; x < 8; x++)
			pixels[y * 8 + x] = (uint8)(y * 10 + x);
	}

	haswell_blt_surface surface = make_surface(8, 8, 4, 8);
	CHECK("valid 8-bit surface alignment",
		haswell_blt_surface_is_valid(surface));
	surface = make_surface(16, 4, 3, 8);
	surface.frame_buffer_offset = 1;
	CHECK("reject unaligned 16-bit framebuffer offset",
		!haswell_blt_surface_is_valid(surface));
	surface = make_surface(32, 2, 2, 8);
	surface.frame_buffer_offset = 2;
	CHECK("reject unaligned 32-bit framebuffer offset",
		!haswell_blt_surface_is_valid(surface));

	// Software raster pitch rules are not Intel BLT command pitch rules.
	surface = make_surface(8, 5, 2, 9);
	CHECK("CPU raster accepts byte-granular 8-bit pitch",
		haswell_cpu_surface_is_valid(surface));
	CHECK("hardware BLT validator retains DWORD pitch requirement",
		!haswell_blt_surface_is_valid(surface));
	uint8 oddPitchPixels[9 * 2];
	memset(oddPitchPixels, 0, sizeof(oddPitchPixels));
	CHECK("CPU fill works with byte-granular 8-bit pitch",
		haswell_cpu_fill_rect(surface, oddPitchPixels, 1, 0, 0, 4, 1,
			0x6c, false));
	CHECK("odd-pitch fill respects row boundaries",
		oddPitchPixels[4] == 0x6c && oddPitchPixels[8] == 0
			&& oddPitchPixels[9] == 0x6c && oddPitchPixels[13] == 0x6c);
	oddPitchPixels[0] = 1;
	oddPitchPixels[1] = 2;
	oddPitchPixels[2] = 3;
	oddPitchPixels[9] = 0;
	oddPitchPixels[10] = 0;
	oddPitchPixels[11] = 0;
	CHECK("CPU copy works with byte-granular 8-bit pitch",
		haswell_cpu_blit_rect(surface, oddPitchPixels, 1, 0, 0, 1, 1, 2, 0));
	CHECK("odd-pitch copy preserves row padding",
		oddPitchPixels[9] == 0 && oddPitchPixels[10] == 1
			&& oddPitchPixels[11] == 2 && oddPitchPixels[12] == 3
			&& oddPitchPixels[8] == 0);
	surface = make_surface(16, 4, 2, 10);
	CHECK("CPU raster accepts non-DWORD 16-bit pitch",
		haswell_cpu_surface_is_valid(surface));
	uint16 oddPitchPixels16[5 * 2];
	memset(oddPitchPixels16, 0, sizeof(oddPitchPixels16));
	CHECK("16-bit fill supports a two-byte-aligned non-DWORD pitch",
		haswell_cpu_fill_rect(surface, (uint8*)oddPitchPixels16, 2,
			0, 0, 3, 1, 0x55aa, false));
	CHECK("16-bit non-DWORD pitch writes both rows correctly",
		oddPitchPixels16[0] == 0x55aa && oddPitchPixels16[3] == 0x55aa
			&& oddPitchPixels16[5] == 0x55aa
			&& oddPitchPixels16[8] == 0x55aa);
	CHECK("CPU raster rejects pitch not divisible by pixel size",
		(surface.pitch = 9, !haswell_cpu_surface_is_valid(surface)));
	surface = make_surface(8, 8, 4, 8);
	surface.frame_buffer_offset = 16;
	surface.graphics_memory_size += 16;
	CHECK("CPU surface accepts an in-aperture framebuffer offset",
		haswell_cpu_surface_is_valid(surface));
	surface.graphics_memory_size -= 1;
	CHECK("CPU surface rejects allocation extending past aperture",
		!haswell_cpu_surface_is_valid(surface));
	surface = make_surface(8, 8, 4, 8);
	surface.pitch = 0xffffffffU;
	CHECK("CPU surface rejects undersized or overflowing row geometry",
		!haswell_cpu_surface_is_valid(surface));
	surface = make_surface(8, 8, 4, 8);
	CHECK("reject maximum unsigned right coordinate",
		!haswell_cpu_rectangle_is_valid(surface, 0, 0, 0xffffffffU, 0));
	CHECK("reject maximum unsigned bottom coordinate",
		!haswell_cpu_rectangle_is_valid(surface, 0, 0, 0, 0xffffffffU));
	CHECK("downward overlapping copy",
		haswell_cpu_blit_rect(surface, pixels, 1, 0, 0, 0, 1, 3, 1));
	CHECK("downward copy preserves first source row",
		pixels[8] == 0 && pixels[9] == 1 && pixels[10] == 2
			&& pixels[11] == 3);
	CHECK("downward copy preserves second source row",
		pixels[16] == 10 && pixels[17] == 11
			&& pixels[18] == 12 && pixels[19] == 13);

	for (uint32 x = 0; x < 8; x++)
		pixels[x] = (uint8)x;
	CHECK("rightward overlapping copy",
		haswell_cpu_blit_rect(surface, pixels, 1, 0, 0, 2, 0, 3, 0));
	CHECK("rightward copy uses memmove semantics",
		pixels[0] == 0 && pixels[1] == 1 && pixels[2] == 0
			&& pixels[3] == 1 && pixels[4] == 2 && pixels[5] == 3);


	// Exercise the opposite vertical direction: top-to-bottom row order is
	// required when the destination is above the source.
	for (uint32 y = 0; y < 4; y++) {
		for (uint32 x = 0; x < 8; x++)
			pixels[y * 8 + x] = (uint8)(y * 10 + x);
	}
	CHECK("upward overlapping copy",
		haswell_cpu_blit_rect(surface, pixels, 1, 0, 1, 0, 0, 3, 1));
	CHECK("upward copy preserves source row",
		pixels[0] == 10 && pixels[1] == 11 && pixels[2] == 12
			&& pixels[3] == 13);
	CHECK("upward copy copies the second source row",
		pixels[8] == 20 && pixels[9] == 21 && pixels[10] == 22
			&& pixels[11] == 23);

	// Leftward horizontal overlap and diagonal downward/right overlap must
	// both preserve the original source bytes.
	for (uint32 x = 0; x < 8; x++)
		pixels[x] = (uint8)x;
	CHECK("leftward overlapping copy",
		haswell_cpu_blit_rect(surface, pixels, 1, 2, 0, 0, 0, 3, 0));
	CHECK("leftward copy uses memmove semantics",
		pixels[0] == 2 && pixels[1] == 3 && pixels[2] == 4
			&& pixels[3] == 5);

	for (uint32 y = 0; y < 4; y++) {
		for (uint32 x = 0; x < 8; x++)
			pixels[y * 8 + x] = (uint8)(y * 10 + x);
	}
	CHECK("diagonal downward/right overlapping copy",
		haswell_cpu_blit_rect(surface, pixels, 1, 0, 0, 1, 1, 2, 1));
	CHECK("diagonal copy preserves both source rows",
		pixels[9] == 0 && pixels[10] == 1 && pixels[11] == 2
			&& pixels[17] == 10 && pixels[18] == 11
			&& pixels[19] == 12);

	// The active pitch may exceed visible row bytes. Raster operations must
	// not overwrite padding between scanlines.
	uint8 paddedPixels[12 * 3];
	memset(paddedPixels, 0x5a, sizeof(paddedPixels));
	surface = make_surface(8, 8, 3, 12);
	CHECK("padded-pitch fill",
		haswell_cpu_fill_rect(surface, paddedPixels, 1, 1, 0, 2, 2,
			0xa5, false));
	CHECK("padded-pitch fill leaves row padding intact",
		paddedPixels[8] == 0x5a && paddedPixels[9] == 0x5a
			&& paddedPixels[10] == 0x5a && paddedPixels[11] == 0x5a
			&& paddedPixels[20] == 0x5a && paddedPixels[23] == 0x5a);


	// Restore the compact-pitch surface for the remaining baseline checks.
	surface = make_surface(8, 8, 4, 8);

	CHECK("8-bit rectangle fill",
		haswell_cpu_fill_rect(surface, pixels, 1, 1, 1, 2, 2, 0xa5, false));
	CHECK("8-bit fill writes every target pixel",
		pixels[9] == 0xa5 && pixels[10] == 0xa5
			&& pixels[17] == 0xa5 && pixels[18] == 0xa5);
	CHECK("8-bit rectangle invert",
		haswell_cpu_fill_rect(surface, pixels, 1, 1, 1, 2, 2, 0, true));
	CHECK("8-bit invert complements target pixels",
		pixels[9] == 0x5a && pixels[10] == 0x5a
			&& pixels[17] == 0x5a && pixels[18] == 0x5a);

	uint16 pixels16[4 * 3];
	memset(pixels16, 0, sizeof(pixels16));
	surface = make_surface(16, 4, 3, 8);
	CHECK("16-bit rectangle fill",
		haswell_cpu_fill_rect(surface, (uint8*)pixels16, 2,
			1, 0, 2, 1, 0x7abc, false));
	CHECK("16-bit fill preserves pixel width",
		pixels16[1] == 0x7abc && pixels16[2] == 0x7abc
			&& pixels16[5] == 0x7abc && pixels16[6] == 0x7abc);
	CHECK("16-bit invert",
		haswell_cpu_fill_rect(surface, (uint8*)pixels16, 2,
			1, 0, 2, 1, 0, true));
	CHECK("16-bit invert complements full words",
		pixels16[1] == 0x8543 && pixels16[2] == 0x8543);

	uint32 pixels32[2 * 2];
	memset(pixels32, 0, sizeof(pixels32));
	surface = make_surface(32, 2, 2, 8);
	CHECK("32-bit rectangle fill",
		haswell_cpu_fill_rect(surface, (uint8*)pixels32, 4,
			0, 0, 1, 1, 0x12345678, false));
	CHECK("32-bit fill writes full color",
		pixels32[0] == 0x12345678 && pixels32[1] == 0x12345678
			&& pixels32[2] == 0x12345678 && pixels32[3] == 0x12345678);
	CHECK("32-bit invert",
		haswell_cpu_fill_rect(surface, (uint8*)pixels32, 4,
			0, 0, 1, 1, 0, true));
	CHECK("32-bit invert complements full dwords",
		pixels32[0] == 0xedcba987 && pixels32[3] == 0xedcba987);

	// Exercise overlap handling for the wider pixel formats as well. The
	// copy helper must preserve complete pixel words, not just byte patterns.
	uint16 overlap16[4] = {0x1111, 0x2222, 0x3333, 0x4444};
	surface = make_surface(16, 4, 1, 8);
	CHECK("16-bit overlapping copy",
		haswell_cpu_blit_rect(surface, (uint8*)overlap16, 2,
			0, 0, 1, 0, 2, 0));
	CHECK("16-bit overlapping copy preserves pixel words",
		overlap16[0] == 0x1111 && overlap16[1] == 0x1111
			&& overlap16[2] == 0x2222 && overlap16[3] == 0x3333);

	uint32 overlap32[4] = {
		0x10203040, 0x50607080, 0x90a0b0c0, 0xd0e0f001
	};
	surface = make_surface(32, 4, 1, 16);
	CHECK("32-bit overlapping copy",
		haswell_cpu_blit_rect(surface, (uint8*)overlap32, 4,
			0, 0, 1, 0, 2, 0));
	CHECK("32-bit overlapping copy preserves pixel words",
		overlap32[0] == 0x10203040
			&& overlap32[1] == 0x10203040
			&& overlap32[2] == 0x50607080
			&& overlap32[3] == 0x90a0b0c0);

	// Coordinates and inclusive dimensions are independently bounded. A
	// maximal 16-bit origin plus extent must not wrap into the surface.
	surface = make_surface(32, 4, 1, 16);
	CHECK("reject source copy extent beyond framebuffer",
		!haswell_cpu_blit_rect(surface, (uint8*)overlap32, 4,
			0xffff, 0, 0, 0, 1, 0));
	CHECK("reject destination copy extent beyond framebuffer",
		!haswell_cpu_blit_rect(surface, (uint8*)overlap32, 4,
			0, 0, 0xffff, 0, 1, 0));

	uint8 before[sizeof(pixels32)];
	memcpy(before, pixels32, sizeof(pixels32));
	CHECK("reject out-of-bounds CPU fill",
		!haswell_cpu_fill_rect(surface, (uint8*)pixels32, 4,
			0, 0, 2, 1, 0xffffffff, false));
	CHECK("rejected fill leaves framebuffer unchanged",
		memcmp(before, pixels32, sizeof(pixels32)) == 0);
	CHECK("reject mismatched pixel width",
		!haswell_cpu_fill_rect(surface, (uint8*)pixels32, 2,
			0, 0, 1, 1, 0, false));
	CHECK("reject unaligned 32-bit framebuffer pointer",
		!haswell_cpu_fill_rect(surface, (uint8*)pixels32 + 1, 4,
			0, 0, 1, 1, 0, false));

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell CPU raster test(s) failed\n",
			sFailures);
		return 1;
	}

	printf("Intel CPU raster tests passed\n");
	return 0;
}
