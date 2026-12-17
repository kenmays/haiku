/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#ifndef HASWELL_CURSOR_H
#define HASWELL_CURSOR_H

#include <stdint.h>

#define HASWELL_CURSOR_SIZE 256
#define HASWELL_CURSOR_BYTES (HASWELL_CURSOR_SIZE * HASWELL_CURSOR_SIZE * 4)
#define HASWELL_CURSOR_ALIGNMENT 65536
#define HASWELL_CURSOR_PAGE_SIZE 4096
#define HASWELL_CURSOR_EXTRA_PTES 2
#define HASWELL_CURSOR_ALLOCATION_BYTES (HASWELL_CURSOR_BYTES \
	+ HASWELL_CURSOR_EXTRA_PTES * HASWELL_CURSOR_PAGE_SIZE)

#define HASWELL_CURSOR_MODE_MASK 0x00000027
#define HASWELL_CURSOR_MODE_64_AND_INVERT 0x00000007
#define HASWELL_CURSOR_MODE_128_AND_INVERT 0x00000002
#define HASWELL_CURSOR_MODE_256_AND_INVERT 0x00000003
#define HASWELL_CURSOR_MODE_64_ARGB 0x00000027
#define HASWELL_CURSOR_MODE_128_ARGB 0x00000022
#define HASWELL_CURSOR_MODE_256_ARGB 0x00000023
#define HASWELL_CURSOR_FBC_ENABLE (1u << 31)
#define HASWELL_CURSOR_FBC_HEIGHT_MASK 0x000000ff
#define HASWELL_CURSOR_GAMMA_ENABLE (1u << 26)
#define HASWELL_CURSOR_PIPE_CSC_ENABLE (1u << 24)
#define HASWELL_CURSOR_CONTROL(mode) ((mode) \
	| HASWELL_CURSOR_GAMMA_ENABLE | HASWELL_CURSOR_PIPE_CSC_ENABLE)
#define HASWELL_CURSOR_CONTROL_ARGB(mode) HASWELL_CURSOR_CONTROL(mode)
#define HASWELL_CURSOR_X_MASK 0x00001fff
#define HASWELL_CURSOR_Y_MASK 0x00000fff
#define HASWELL_CURSOR_X_SIGN 0x00008000
#define HASWELL_CURSOR_Y_SIGN 0x80000000
#define HASWELL_CURSOR_X_MAX 0x1fff
#define HASWELL_CURSOR_Y_MAX 0x0fff

// Values intentionally match Haiku's pipe_index enum (A=1, B=2, C=3).
enum haswell_cursor_pipe {
	HASWELL_CURSOR_PIPE_A = 1,
	HASWELL_CURSOR_PIPE_B = 2,
	HASWELL_CURSOR_PIPE_C = 3
};

struct haswell_cursor_registers {
	uint32_t control;
	uint32_t base;
	uint32_t position;
	uint32_t fbcControl;
	uint32_t live;
};

static inline bool
haswell_cursor_get_registers(uint32_t pipe,
	haswell_cursor_registers& registers)
{
	uint32_t offset;
	switch (pipe) {
		case HASWELL_CURSOR_PIPE_A:
			offset = 0;
			break;
		case HASWELL_CURSOR_PIPE_B:
			offset = 0x1000;
			break;
		case HASWELL_CURSOR_PIPE_C:
			offset = 0x2000;
			break;
		default:
			return false;
	}

	// Encoded REGS_NORTH_PLANE_CONTROL offsets; the register-block base
	// contributes 0x70000 to the final MMIO address.
	registers.control = 0x0080 + offset;
	registers.base = 0x0084 + offset;
	registers.position = 0x0088 + offset;
	registers.fbcControl = 0x00a0 + offset;
	registers.live = 0x00ac + offset;
	return true;
}

static inline bool
haswell_cursor_encode_position(int32_t x, int32_t y, uint16_t hotX,
	uint16_t hotY, uint32_t& encoded)
{
	x -= hotX;
	y -= hotY;

	if (x < -(int32_t)HASWELL_CURSOR_X_MAX
		|| x > (int32_t)HASWELL_CURSOR_X_MAX
		|| y < -(int32_t)HASWELL_CURSOR_Y_MAX
		|| y > (int32_t)HASWELL_CURSOR_Y_MAX)
		return false;

	uint32_t posX = (uint32_t)(x < 0 ? -x : x);
	uint32_t posY = (uint32_t)(y < 0 ? -y : y);
	encoded = (posY << 16) | posX;
	if (x < 0)
		encoded |= HASWELL_CURSOR_X_SIGN;
	if (y < 0)
		encoded |= HASWELL_CURSOR_Y_SIGN;
	return true;
}

static inline bool
haswell_cursor_intersects_display(int32_t x, int32_t y, uint16_t hotX,
	uint16_t hotY, uint32_t cursorWidth, uint32_t cursorHeight,
	uint32_t displayWidth, uint32_t displayHeight)
{
	if ((cursorWidth != 64 && cursorWidth != 128 && cursorWidth != 256)
		|| cursorHeight == 0 || cursorHeight > cursorWidth)
		return false;
	int32_t left = x - hotX;
	int32_t top = y - hotY;
	int32_t right = left + (int32_t)cursorWidth;
	int32_t bottom = top + (int32_t)cursorHeight;

	if (displayWidth == 0 || displayHeight == 0)
		return false;
	if (right <= 0 || bottom <= 0
		|| left >= (int32_t)displayWidth
		|| top >= (int32_t)displayHeight)
		return false;

	// Haswell requires the cursor not to span both the left and right
	// edges of the pipe source image.
	if (left < 0 && right > (int32_t)displayWidth)
		return false;
	return true;
}


static inline uint32_t
haswell_cursor_mode_for_size(uint32_t width, uint32_t height)
{
	uint32_t size = width > height ? width : height;
	if (size == 0 || size > 256)
		return 0;
	if (size <= 64)
		return HASWELL_CURSOR_MODE_64_ARGB;
	if (size <= 128)
		return HASWELL_CURSOR_MODE_128_ARGB;
	return HASWELL_CURSOR_MODE_256_ARGB;
}

static inline uint32_t
haswell_cursor_and_invert_mode_for_size(uint32_t width, uint32_t height)
{
	uint32_t size = width > height ? width : height;
	if (size == 0 || size > 256)
		return 0;
	if (size <= 64)
		return HASWELL_CURSOR_MODE_64_AND_INVERT;
	if (size <= 128)
		return HASWELL_CURSOR_MODE_128_AND_INVERT;
	return HASWELL_CURSOR_MODE_256_AND_INVERT;
}

static inline uint32_t
haswell_cursor_size_for_mode(uint32_t mode)
{
	switch (mode & HASWELL_CURSOR_MODE_MASK) {
		case HASWELL_CURSOR_MODE_64_AND_INVERT:
		case HASWELL_CURSOR_MODE_64_ARGB: return 64;
		case HASWELL_CURSOR_MODE_128_AND_INVERT:
		case HASWELL_CURSOR_MODE_128_ARGB: return 128;
		case HASWELL_CURSOR_MODE_256_AND_INVERT:
		case HASWELL_CURSOR_MODE_256_ARGB: return 256;
		default: return 0;
	}
}

static inline bool
haswell_cursor_get_fbc_control(uint32_t mode, uint32_t height,
	uint32_t& control, uint32_t& effectiveHeight)
{
	uint32_t width = haswell_cursor_size_for_mode(mode);
	if (width == 0 || height == 0 || height > width)
		return false;
	// CUR_FBC_CTL cannot reduce below eight lines. The cleared image rows
	// after the logical height remain transparent.
	effectiveHeight = height < 8 ? 8 : height;
	if (effectiveHeight >= width) {
		control = 0;
		return true;
	}
	// Size reduction is not supported for 2bpp cursor formats. All modes
	// accepted here are 32bpp ARGB or AND/INVERT.
	control = HASWELL_CURSOR_FBC_ENABLE | (effectiveHeight - 1);
	return true;
}

static inline uint32_t
haswell_cursor_mask_to_and_invert(bool andBit, bool xorBit)
{
	// 32bpp AND/INVERT cursor format: alpha FF is opaque, 00 is
	// transparent, and any other alpha value requests destination invert.
	if (andBit && !xorBit)
		return 0x00000000;
	if (!andBit && !xorBit)
		return 0xff000000;
	if (!andBit && xorBit)
		return 0xffffffff;
	return 0x01000000;
}


static inline uint32_t
haswell_cursor_convert_pixel(const uint8_t* source, bool sourceBigEndian,
	bool sourceHasAlpha)
{
	uint8_t blue;
	uint8_t green;
	uint8_t red;
	uint8_t alpha;

	if (sourceBigEndian) {
		alpha = sourceHasAlpha ? source[0] : 0xff;
		red = source[1];
		green = source[2];
		blue = source[3];
	} else {
		blue = source[0];
		green = source[1];
		red = source[2];
		alpha = sourceHasAlpha ? source[3] : 0xff;
	}

	if (alpha == 0)
		return 0;
	// Haswell ARGB cursor channels must be premultiplied by alpha.
	red = (uint8_t)(((uint32_t)red * alpha + 127) / 255);
	green = (uint8_t)(((uint32_t)green * alpha + 127) / 255);
	blue = (uint8_t)(((uint32_t)blue * alpha + 127) / 255);
	return ((uint32_t)alpha << 24) | ((uint32_t)red << 16)
		| ((uint32_t)green << 8) | blue;
}


static inline bool
haswell_cursor_align_surface_offset(uint64_t allocationOffset,
	uint64_t allocationSize, uint32_t& surfaceOffset)
{
	if (allocationOffset > UINT64_MAX - (HASWELL_CURSOR_ALIGNMENT - 1))
		return false;

	uint64_t alignedOffset = (allocationOffset + HASWELL_CURSOR_ALIGNMENT - 1)
		& ~((uint64_t)HASWELL_CURSOR_ALIGNMENT - 1);
	if (alignedOffset == 0)
		alignedOffset = HASWELL_CURSOR_ALIGNMENT;
	uint64_t padding = alignedOffset - allocationOffset;
	if (padding > allocationSize
		|| HASWELL_CURSOR_ALLOCATION_BYTES > allocationSize - padding
		|| alignedOffset > UINT32_MAX)
		return false;

	surfaceOffset = (uint32_t)alignedOffset;
	return true;
}


static inline bool
haswell_cursor_validate_surface(uint64_t graphicsAddress,
	uint64_t allocationSize)
{
	return graphicsAddress != 0
		&& (graphicsAddress & (HASWELL_CURSOR_ALIGNMENT - 1)) == 0
		&& allocationSize >= HASWELL_CURSOR_ALLOCATION_BYTES
		&& graphicsAddress <= UINT32_MAX
		&& graphicsAddress + HASWELL_CURSOR_ALLOCATION_BYTES
			<= (uint64_t)UINT32_MAX + 1;
}

#endif // HASWELL_CURSOR_H
