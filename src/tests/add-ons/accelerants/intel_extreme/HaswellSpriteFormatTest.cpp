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
			printf("FAIL: %s\\n", name); \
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

	if (sFailures != 0) {
		printf("%" B_PRId32 " test(s) failed\\n", sFailures);
		return 1;
	}

	printf("All Haswell sprite format tests passed.\\n");
	return 0;
}
