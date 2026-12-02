/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_sprite_format.h"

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
	haswell_sprite_format_mapping mapping = {};

	CHECK("B_RGB32 maps to BGRX8888",
		haswell_get_sprite_format_for_color_space(B_RGB32, mapping)
			&& mapping.format == HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888
			&& !mapping.rgb_order_rgbx
			&& mapping.bytes_per_pixel == 4);

	CHECK("B_YCbCr422 maps to YUYV",
		haswell_get_sprite_format_for_color_space(B_YCbCr422, mapping)
			&& mapping.format == HASWELL_SPRITE_PIXEL_FORMAT_YUV422
			&& mapping.yuv_order == HASWELL_SPRITE_YUV_ORDER_YUYV
			&& mapping.bytes_per_pixel == 2);

	CHECK("reject B_RGB15",
		!haswell_get_sprite_format_for_color_space(B_RGB15, mapping));

	CHECK("reject B_RGB16",
		!haswell_get_sprite_format_for_color_space(B_RGB16, mapping));

	CHECK("reject B_RGBA32 pending alpha/order validation",
		!haswell_get_sprite_format_for_color_space(B_RGBA32, mapping));

	CHECK("reject big-endian B_RGB32",
		!haswell_get_sprite_format_for_color_space(B_RGB32_BIG, mapping));

	CHECK("reject B_YUV422 distinct from B_YCbCr422",
		!haswell_get_sprite_format_for_color_space(B_YUV422, mapping));

	haswell_sprite_descriptor descriptor = {};
	descriptor.aperture_base = 0x10000000;
	descriptor.aperture_size = 64 * 1024 * 1024;
	descriptor.allocation_base = 0x10001000;
	descriptor.allocation_size = 640 * 480 * 4;
	descriptor.stride = 2560;
	descriptor.width = 640;
	descriptor.height = 480;
	descriptor.pipe_width = 1920;
	descriptor.pipe_height = 1080;
	haswell_sprite_program program = {};

	CHECK("build program directly from B_RGB32",
		haswell_build_sprite_program_for_color_space(INTEL_PIPE_A,
			descriptor, B_RGB32, program) == HASWELL_SPRITE_VALID
			&& (program.control & HASWELL_SPRITE_FORMAT_MASK)
				== HASWELL_SPRITE_FORMAT_RGBX8888
			&& (program.control & HASWELL_SPRITE_RGB_ORDER_RGBX) == 0);

	descriptor.allocation_size = 640 * 480 * 2;
	descriptor.stride = 1280;
	CHECK("build program directly from B_YCbCr422",
		haswell_build_sprite_program_for_color_space(INTEL_PIPE_B,
			descriptor, B_YCbCr422, program) == HASWELL_SPRITE_VALID
			&& (program.control & HASWELL_SPRITE_FORMAT_MASK)
				== HASWELL_SPRITE_FORMAT_YUV422
			&& (program.control & HASWELL_SPRITE_YUV_ORDER_MASK)
				== HASWELL_SPRITE_YUV_ORDER_YUYV);

	CHECK("reject unsupported color space in program builder",
		haswell_build_sprite_program_for_color_space(INTEL_PIPE_A,
			descriptor, B_RGB16, program) == HASWELL_SPRITE_INVALID_FORMAT
			&& program.writeCount == 0);

	if (sFailures != 0) {
		printf("%" B_PRId32 " test(s) failed\n", sFailures);
		return 1;
	}

	printf("All Haswell sprite format tests passed.\n");
	return 0;
}
