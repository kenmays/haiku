/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure validation for the conservative Haswell Gen7.5 sprite path.
 */

#ifndef INTEL_HASWELL_SPRITE_VALIDATION_H
#define INTEL_HASWELL_SPRITE_VALIDATION_H

#include "intel_extreme.h"


enum haswell_sprite_pixel_format {
	HASWELL_SPRITE_PIXEL_FORMAT_UNSUPPORTED = 0,
	HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888,
	HASWELL_SPRITE_PIXEL_FORMAT_YUV422
};


enum haswell_sprite_validation_result {
	HASWELL_SPRITE_VALID = 0,
	HASWELL_SPRITE_INVALID_ARGUMENT,
	HASWELL_SPRITE_INVALID_FORMAT,
	HASWELL_SPRITE_INVALID_ALLOCATION,
	HASWELL_SPRITE_INVALID_STRIDE,
	HASWELL_SPRITE_INVALID_GEOMETRY
};


struct haswell_sprite_descriptor {
	uint64 aperture_base;
	uint64 aperture_size;
	uint64 allocation_base;
	uint64 allocation_size;

	uint32 stride;
	uint32 width;
	uint32 height;
	uint32 position_x;
	uint32 position_y;
	uint32 pipe_width;
	uint32 pipe_height;

	haswell_sprite_pixel_format format;
};


/*
 * Validate a linear, unscaled, unrotated sprite. This routine intentionally
 * does not map Haiku color_space values to hardware formats: callers must
 * establish that mapping separately before constructing this descriptor.
 */
static inline haswell_sprite_validation_result
haswell_validate_sprite_descriptor(
	const haswell_sprite_descriptor& descriptor)
{
	if (descriptor.aperture_size == 0 || descriptor.allocation_size == 0
		|| descriptor.width == 0 || descriptor.height == 0
		|| descriptor.pipe_width == 0 || descriptor.pipe_height == 0) {
		return HASWELL_SPRITE_INVALID_ARGUMENT;
	}

	uint32 bytesPerPixel;
	switch (descriptor.format) {
		case HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888:
			bytesPerPixel = 4;
			break;
		case HASWELL_SPRITE_PIXEL_FORMAT_YUV422:
			bytesPerPixel = 2;
			if ((descriptor.width & 1) != 0)
				return HASWELL_SPRITE_INVALID_FORMAT;
			break;
		default:
			return HASWELL_SPRITE_INVALID_FORMAT;
	}

	if (descriptor.allocation_base < descriptor.aperture_base)
		return HASWELL_SPRITE_INVALID_ALLOCATION;

	// Treat both ranges as half-open address intervals. Reject a wrapped
	// aperture end before using its size to prove that the allocation fits.
	const uint64 maxAddress = ~(uint64)0;
	if (descriptor.aperture_base > maxAddress - descriptor.aperture_size
		|| descriptor.allocation_base
			> maxAddress - descriptor.allocation_size) {
		return HASWELL_SPRITE_INVALID_ALLOCATION;
	}

	uint64 apertureOffset = descriptor.allocation_base
		- descriptor.aperture_base;
	if (apertureOffset > descriptor.aperture_size
		|| descriptor.allocation_size
			> descriptor.aperture_size - apertureOffset
		|| (apertureOffset & 0xfff) != 0
		|| (descriptor.allocation_base & 0xfff) != 0
		|| apertureOffset > 0xffffffffULL) {
		return HASWELL_SPRITE_INVALID_ALLOCATION;
	}

	// The SPR_SIZE fields are 12-bit, zero-based dimensions.
	if (descriptor.width > 4096 || descriptor.height > 4096
		|| descriptor.position_x > 0xffff
		|| descriptor.position_y > 0xffff
		|| descriptor.position_x + (uint64)descriptor.width
			> descriptor.pipe_width
		|| descriptor.position_y + (uint64)descriptor.height
			> descriptor.pipe_height) {
		return HASWELL_SPRITE_INVALID_GEOMETRY;
	}

	uint64 rowBytes = (uint64)descriptor.width * bytesPerPixel;
	if (descriptor.stride < rowBytes
		|| descriptor.stride > HASWELL_SPRITE_STRIDE_MAX
		|| (descriptor.stride & (HASWELL_SPRITE_STRIDE_ALIGNMENT - 1)) != 0) {
		return HASWELL_SPRITE_INVALID_STRIDE;
	}

	// Prove the final visible byte is inside the allocation without allowing
	// multiplication or addition to wrap.
	uint64 precedingRows = (uint64)(descriptor.height - 1) * descriptor.stride;
	if (precedingRows > descriptor.allocation_size
		|| rowBytes > descriptor.allocation_size - precedingRows) {
		return HASWELL_SPRITE_INVALID_ALLOCATION;
	}

	return HASWELL_SPRITE_VALID;
}

#endif // INTEL_HASWELL_SPRITE_VALIDATION_H
