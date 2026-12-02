/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "sprite_validation.h"

#include <stdio.h>
#include <stdlib.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


static haswell_sprite_descriptor
valid_rgb_descriptor()
{
	haswell_sprite_descriptor descriptor = {};
	descriptor.aperture_base = 0x10000000;
	descriptor.aperture_size = 64 * 1024 * 1024;
	descriptor.allocation_base = 0x10001000;
	descriptor.allocation_size = 640 * 480 * 4;
	descriptor.stride = 2560;
	descriptor.width = 640;
	descriptor.height = 480;
	descriptor.position_x = 100;
	descriptor.position_y = 50;
	descriptor.pipe_width = 1920;
	descriptor.pipe_height = 1080;
	descriptor.format = HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888;
	return descriptor;
}


static haswell_sprite_overlay_request
valid_overlay_request()
{
	haswell_sprite_overlay_request request = {};
	request.window_x = 100;
	request.window_y = 50;
	request.window_width = 640;
	request.window_height = 480;
	request.view_x = 0;
	request.view_y = 0;
	request.view_width = 640;
	request.view_height = 480;
	request.buffer_width = 1280;
	request.buffer_height = 720;
	request.pipe_width = 1920;
	request.pipe_height = 1080;
	return request;
}


int
main()
{
	haswell_sprite_descriptor descriptor = valid_rgb_descriptor();
	CHECK("valid RGBX descriptor",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_VALID);

	descriptor.format = HASWELL_SPRITE_PIXEL_FORMAT_YUV422;
	descriptor.stride = 1280;
	descriptor.allocation_size = 1280 * 480;
	CHECK("valid even-width YUV422",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_VALID);

	descriptor.width = 639;
	CHECK("reject odd YUV422 width",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_FORMAT);

	descriptor = valid_rgb_descriptor();
	descriptor.format = HASWELL_SPRITE_PIXEL_FORMAT_UNSUPPORTED;
	CHECK("reject unknown format",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_FORMAT);

	descriptor = valid_rgb_descriptor();
	descriptor.allocation_base = 0x0ffff000;
	CHECK("reject allocation before aperture",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ALLOCATION);

	descriptor = valid_rgb_descriptor();
	descriptor.allocation_base += 1;
	CHECK("reject unaligned surface",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ALLOCATION);

	descriptor = valid_rgb_descriptor();
	descriptor.allocation_size--;
	CHECK("reject truncated allocation",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ALLOCATION);

	descriptor = valid_rgb_descriptor();
	descriptor.allocation_size = descriptor.aperture_size;
	CHECK("reject allocation beyond aperture",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ALLOCATION);

	descriptor = valid_rgb_descriptor();
	descriptor.aperture_base = ~(uint64)0 - 0x1fff;
	descriptor.aperture_size = 0x4000;
	descriptor.allocation_base = ~(uint64)0 - 0xfff;
	descriptor.allocation_size = 4096;
	CHECK("reject wrapped aperture end",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ALLOCATION);

	descriptor = valid_rgb_descriptor();
	descriptor.stride = 2561;
	CHECK("reject non-64-byte stride",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_STRIDE);

	descriptor = valid_rgb_descriptor();
	descriptor.stride = HASWELL_SPRITE_STRIDE_MAX + 64;
	CHECK("reject stride above 16 KiB",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_STRIDE);

	descriptor = valid_rgb_descriptor();
	descriptor.stride = 64;
	CHECK("reject stride shorter than row",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_STRIDE);

	descriptor = valid_rgb_descriptor();
	descriptor.position_x = 1281;
	CHECK("reject horizontal pipe overflow",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_GEOMETRY);

	descriptor = valid_rgb_descriptor();
	descriptor.position_y = 601;
	CHECK("reject vertical pipe overflow",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_GEOMETRY);

	descriptor = valid_rgb_descriptor();
	descriptor.width = 4097;
	CHECK("reject width beyond SPR_SIZE field",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_GEOMETRY);

	descriptor = valid_rgb_descriptor();
	descriptor.height = 0;
	CHECK("reject zero height",
		haswell_validate_sprite_descriptor(descriptor) == HASWELL_SPRITE_INVALID_ARGUMENT);

	haswell_sprite_overlay_request request = valid_overlay_request();
	haswell_sprite_overlay_geometry geometry = {};
	CHECK("accept conservative 1:1 overlay request",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_VALID);
	CHECK("map source and destination rectangles",
		geometry.source_x == 0 && geometry.source_y == 0
			&& geometry.destination_x == 100
			&& geometry.destination_y == 50
			&& geometry.width == 640 && geometry.height == 480);

	request = valid_overlay_request();
	request.window_width = 320;
	CHECK("reject scaled overlay request",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.window_x = -1;
	CHECK("reject negative overlay placement",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.view_x = 1;
	CHECK("reject nonzero source X until offset programming is enabled",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.view_y = 1;
	CHECK("reject nonzero source Y until offset programming is enabled",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.clipped_left = 1;
	CHECK("reject clipped overlay request",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_FORMAT);

	request = valid_overlay_request();
	request.feature_flags = 1;
	CHECK("reject overlay feature flags",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_FORMAT);

	request = valid_overlay_request();
	request.view_x = 700;
	CHECK("reject source rectangle beyond buffer",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.window_x = 1500;
	CHECK("reject destination rectangle beyond pipe",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_GEOMETRY);

	request = valid_overlay_request();
	request.window_height = 0;
	CHECK("reject zero-sized overlay window",
		haswell_validate_sprite_overlay_request(request, geometry)
			== HASWELL_SPRITE_INVALID_ARGUMENT);

	if (sFailures != 0) {
		printf("%ld sprite descriptor validation test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell sprite descriptor validation tests passed\n");
	return 0;
}
