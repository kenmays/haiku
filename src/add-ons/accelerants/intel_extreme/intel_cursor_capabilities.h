/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Generation-specific legacy Intel cursor constraints cross-checked against
 * Linux i915. This is validation metadata only; it does not enable a runtime
 * cursor path.
 */

#ifndef INTEL_CURSOR_CAPABILITIES_H
#define INTEL_CURSOR_CAPABILITIES_H

#include <stdint.h>


enum intel_legacy_cursor_platform {
	INTEL_CURSOR_PLATFORM_I830,
	INTEL_CURSOR_PLATFORM_I85X,
	INTEL_CURSOR_PLATFORM_I915_I945,
	INTEL_CURSOR_PLATFORM_I845,
	INTEL_CURSOR_PLATFORM_I865,
	INTEL_CURSOR_PLATFORM_G4X,
	INTEL_CURSOR_PLATFORM_GEN5,
	INTEL_CURSOR_PLATFORM_GEN6
};


struct intel_legacy_cursor_capabilities {
	uint32_t minimumPhysicalAlignment;
	uint32_t maximumStride;
	uint32_t maximumCursorWidth;
	bool usesArgb32;
	bool hasStrideField;
	bool hasIndependentHeight;
	bool requiresPipeSelect;
	bool usesPipeLocalRegisters;
	bool requiresTrickleFeedDisable;
};


static inline bool
intel_legacy_cursor_capabilities_for_platform(
	enum intel_legacy_cursor_platform platform, bool vt-dWorkaround,
	intel_legacy_cursor_capabilities& capabilities)
{
	intel_legacy_cursor_capabilities result = {};
	result.usesArgb32 = true;

	switch (platform) {
		case INTEL_CURSOR_PLATFORM_I830:
			// Almador erratum: 32bpp cursor surface is 16 KiB aligned.
			result.minimumPhysicalAlignment = 16 * 1024;
			result.maximumStride = 256 * 4;
			result.maximumCursorWidth = 64;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I85X:
			result.minimumPhysicalAlignment = 256;
			result.maximumStride = 256 * 4;
			result.maximumCursorWidth = 64;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I915_I945:
			result.minimumPhysicalAlignment = vt-dWorkaround
				? 64 * 1024 : 4 * 1024;
			result.maximumStride = 256 * 4;
			result.maximumCursorWidth = 256;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I845:
			result.minimumPhysicalAlignment = 32;
			result.maximumStride = 256;
			result.maximumCursorWidth = 64;
			result.hasStrideField = true;
			result.hasIndependentHeight = true;
			break;

		case INTEL_CURSOR_PLATFORM_I865:
			result.minimumPhysicalAlignment = 32;
			result.maximumStride = 2048;
			result.maximumCursorWidth = 512;
			result.hasStrideField = true;
			result.hasIndependentHeight = true;
			break;

		case INTEL_CURSOR_PLATFORM_G4X:
		case INTEL_CURSOR_PLATFORM_GEN5:
		case INTEL_CURSOR_PLATFORM_GEN6:
			result.minimumPhysicalAlignment = vt-dWorkaround
				? 64 * 1024 : 4 * 1024;
			result.maximumStride = 256 * 4;
			result.maximumCursorWidth = 256;
			result.usesPipeLocalRegisters = true;
			result.requiresTrickleFeedDisable
				= platform == INTEL_CURSOR_PLATFORM_GEN6;
			break;

		default:
			return false;
	}

	capabilities = result;
	return true;
}


static inline bool
intel_legacy_cursor_stride_valid(
	const intel_legacy_cursor_capabilities& capabilities,
	uint32_t width, uint32_t stride)
{
	if (width == 0 || stride == 0 || stride > capabilities.maximumStride
		|| width > capabilities.maximumStride / 4)
		return false;

	if (capabilities.hasStrideField) {
		// i845/i865 use a power-of-two byte stride selected from 256,
		// 512, 1024, or 2048. Linux i915 computes this as
		// roundup_pow_of_two(width) * 4, not width * 4.
		uint32_t paddedWidth = 1;
		while (paddedWidth < width)
			paddedWidth <<= 1;
		return stride == paddedWidth * 4;
	}

	return stride == width * 4;
}


static inline bool
intel_legacy_cursor_dimensions_valid(
	const intel_legacy_cursor_capabilities& capabilities,
	uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
		return false;

	if (capabilities.hasIndependentHeight) {
		// 845G supports a 64-pixel-wide cursor; 865G supports widths
		// through 512 in 64-pixel increments. Height is independently
		// encoded in the 10-bit size field.
		return width <= capabilities.maximumCursorWidth
			&& (width & 63) == 0 && height <= 1023;
	}

	if (width > capabilities.maximumCursorWidth)
		return false;

	if (width != 64 && width != 128 && width != 256)
		return false;

	return height == width;
}


#define INTEL_I845_CURSOR_ENABLE 0x80000000
#define INTEL_I845_CURSOR_FORMAT_ARGB 0x04000000


static inline bool
intel_i845_cursor_encode_size(uint32_t width, uint32_t height,
	uint32_t& size)
{
	if (width != 64
		|| height == 0 || height > 1023)
		return false;

	size = (height << 12) | width;
	return true;
}


static inline bool
intel_i845_cursor_encode_control(uint32_t width, uint32_t stride,
	uint32_t& control)
{
	if (width == 0 || width > 512 || (width & 63) != 0)
		return false;

	uint32_t paddedWidth = 1;
	while (paddedWidth < width)
		paddedWidth <<= 1;
	if (stride != paddedWidth * 4)
		return false;

	uint32_t strideEncoding;
	switch (stride) {
		case 256:
			strideEncoding = 0;
			break;
		case 512:
			strideEncoding = 1;
			break;
		case 1024:
			strideEncoding = 2;
			break;
		case 2048:
			strideEncoding = 3;
			break;
		default:
			return false;
	}

	control = INTEL_I845_CURSOR_ENABLE | INTEL_I845_CURSOR_FORMAT_ARGB
		| (strideEncoding << 28);
	return true;
}


#define INTEL_I9XX_CURSOR_PIPE_SELECT_MASK 0x30000000
#define INTEL_I9XX_CURSOR_MODE_MASK 0x00000027
#define INTEL_I9XX_CURSOR_MODE_64_ARGB_AX 0x00000027
#define INTEL_I9XX_CURSOR_MODE_128_ARGB_AX 0x00000022
#define INTEL_I9XX_CURSOR_MODE_256_ARGB_AX 0x00000023
#define INTEL_I9XX_CURSOR_X_SIGN 0x00008000
#define INTEL_I9XX_CURSOR_Y_SIGN 0x80000000


static inline bool
intel_i9xx_cursor_control_for_size(uint32_t width, uint32_t pipeOrdinal,
	bool requiresPipeSelect, uint32_t& control)
{
	uint32_t mode;
	switch (width) {
		case 64:
			mode = INTEL_I9XX_CURSOR_MODE_64_ARGB_AX;
			break;
		case 128:
			mode = INTEL_I9XX_CURSOR_MODE_128_ARGB_AX;
			break;
		case 256:
			mode = INTEL_I9XX_CURSOR_MODE_256_ARGB_AX;
			break;
		default:
			return false;
	}

	if (requiresPipeSelect) {
		if (pipeOrdinal > 2)
			return false;
		mode |= pipeOrdinal << 28;
	}

	control = mode;
	return true;
}


static inline bool
intel_i9xx_cursor_encode_position(int32_t x, int32_t y, uint32_t& position)
{
	if (x < -32767 || x > 32767 || y < -32767 || y > 32767)
		return false;

	uint32_t encodedX = (uint32_t)(x < 0 ? -x : x);
	uint32_t encodedY = (uint32_t)(y < 0 ? -y : y);
	position = encodedX | (encodedY << 16);
	if (x < 0)
		position |= INTEL_I9XX_CURSOR_X_SIGN;
	if (y < 0)
		position |= INTEL_I9XX_CURSOR_Y_SIGN;
	return true;
}


#endif // INTEL_CURSOR_CAPABILITIES_H
