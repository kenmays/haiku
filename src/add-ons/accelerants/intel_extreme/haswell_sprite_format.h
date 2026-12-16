/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Explicit Haiku-to-Haswell sprite source format mapping.
 */

#ifndef INTEL_HASWELL_SPRITE_FORMAT_H
#define INTEL_HASWELL_SPRITE_FORMAT_H

#include "haswell_sprite_program.h"

#include <GraphicsDefs.h>


struct haswell_sprite_format_mapping {
	haswell_sprite_pixel_format format;
	haswell_sprite_yuv_order yuv_order;
	bool rgb_order_rgbx;
	uint32 bytes_per_pixel;
};


/*
 * Map only formats whose byte order is specified by Haiku and represented
 * unambiguously by the Haswell Gen7.5 sprite plane.
 *
 * B_RGB32 is little-endian B,G,R,X memory order. It maps to the Haswell
 * 32-bit BGRX sprite format (RGB_ORDER clear).
 *
 * B_YCbCr422 is Y0,Cb0,Y1,Cr0 byte order, exactly the Haswell YUYV packing.
 * Haiku GraphicsDefs.h also specifies video-range samples (Y 16..235,
 * Cb/Cr 16..240 centered at 128). The native path therefore keeps the
 * Haswell default limited-range correction and BT.601 conversion; the
 * overlay API has no per-buffer BT.709/full-range selection.
 *
 * Do not infer support for other Haiku formats from matching bit depth.
 */
static inline bool
haswell_get_sprite_format_for_color_space(uint32 colorSpace,
	haswell_sprite_format_mapping& mapping)
{
	mapping = {};
	switch (colorSpace) {
		case B_RGB32:
			mapping.format = HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888;
			mapping.yuv_order = HASWELL_SPRITE_YUV_ORDER_YUYV;
			mapping.rgb_order_rgbx = false;
			mapping.bytes_per_pixel = 4;
			return true;

		case B_YCbCr422:
			mapping.format = HASWELL_SPRITE_PIXEL_FORMAT_YUV422;
			mapping.yuv_order = HASWELL_SPRITE_YUV_ORDER_YUYV;
			mapping.rgb_order_rgbx = false;
			mapping.bytes_per_pixel = 2;
			return true;

		default:
			return false;
	}
}


/*
 * End-to-end pure builder for callers that have a Haiku color_space. The
 * descriptor's format member is deliberately overwritten from the verified
 * mapping so a caller cannot accidentally pair a B_RGB32 buffer with YUV
 * control bits (or vice versa).
 */
static inline haswell_sprite_validation_result
haswell_build_sprite_program_for_color_space(pipe_index pipe,
	haswell_sprite_descriptor descriptor, uint32 colorSpace,
	haswell_sprite_program& program)
{
	haswell_sprite_format_mapping mapping;
	if (!haswell_get_sprite_format_for_color_space(colorSpace, mapping)) {
		program = {};
		return HASWELL_SPRITE_INVALID_FORMAT;
	}

	descriptor.format = mapping.format;
	return haswell_build_sprite_program(pipe, descriptor, mapping.yuv_order,
		mapping.rgb_order_rgbx, program);
}



struct haswell_sprite_allocation_layout {
	uint32 stride;
	uint32 allocation_size;
};


/*
 * Calculate the exact linear backing-store layout used by the conservative
 * sprite path. The allocation ioctl accepts a 32-bit byte count, and the
 * sprite stride register requires 64-byte alignment. Allocation base
 * alignment is requested separately from the graphics-memory allocator.
 */
static inline haswell_sprite_validation_result
haswell_compute_sprite_allocation_layout(uint32 colorSpace, uint32 width,
	uint32 height, haswell_sprite_allocation_layout& layout)
{
	layout = {};
	if (width == 0 || height == 0 || width > 4096 || height > 4096)
		return HASWELL_SPRITE_INVALID_GEOMETRY;

	haswell_sprite_format_mapping mapping;
	if (!haswell_get_sprite_format_for_color_space(colorSpace, mapping))
		return HASWELL_SPRITE_INVALID_FORMAT;

	if (mapping.format == HASWELL_SPRITE_PIXEL_FORMAT_YUV422
		&& (width & 1) != 0) {
		return HASWELL_SPRITE_INVALID_FORMAT;
	}

	uint64 rowBytes = (uint64)width * mapping.bytes_per_pixel;
	uint64 stride = (rowBytes + HASWELL_SPRITE_STRIDE_ALIGNMENT - 1)
		& ~((uint64)HASWELL_SPRITE_STRIDE_ALIGNMENT - 1);
	if (stride > HASWELL_SPRITE_STRIDE_MAX)
		return HASWELL_SPRITE_INVALID_STRIDE;

	uint64 allocationSize = stride * height;
	if (allocationSize == 0 || allocationSize > 0xffffffffULL)
		return HASWELL_SPRITE_INVALID_ALLOCATION;

	layout.stride = (uint32)stride;
	layout.allocation_size = (uint32)allocationSize;
	return HASWELL_SPRITE_VALID;
}


#endif // INTEL_HASWELL_SPRITE_FORMAT_H
