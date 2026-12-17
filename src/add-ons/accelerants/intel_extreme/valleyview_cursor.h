/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * ValleyView (Bay Trail) hardware cursor constraints. This header contains
 * pure validation/encoding helpers only; it does not enable MMIO programming.
 */

#ifndef VALLEYVIEW_CURSOR_H
#define VALLEYVIEW_CURSOR_H

#include <stdint.h>

#define VLV_CURSOR_SIZE 256
#define VLV_CURSOR_BYTES (VLV_CURSOR_SIZE * VLV_CURSOR_SIZE * 4)
#define VLV_CURSOR_ALIGNMENT 4096

#define VLV_CURSOR_MODE_MASK 0x00000027
#define VLV_CURSOR_MODE_64_ARGB 0x00000027
#define VLV_CURSOR_MODE_128_ARGB 0x00000022
#define VLV_CURSOR_MODE_256_ARGB 0x00000023
#define VLV_CURSOR_GAMMA_ENABLE (1u << 26)
#define VLV_CURSOR_PIPE_CSC_ENABLE (1u << 24)
#define VLV_CURSOR_CONTROL(mode) ((mode) | VLV_CURSOR_GAMMA_ENABLE \
	| VLV_CURSOR_PIPE_CSC_ENABLE)

#define VLV_CURSOR_X_MASK 0x00001fff
#define VLV_CURSOR_Y_MASK 0x00000fff
#define VLV_CURSOR_X_SIGN 0x00008000
#define VLV_CURSOR_Y_SIGN 0x80000000

static inline uint32_t
valleyview_cursor_mode_for_size(uint32_t width, uint32_t height)
{
	uint32_t size = width > height ? width : height;
	if (size == 0 || size > VLV_CURSOR_SIZE)
		return 0;
	if (size <= 64)
		return VLV_CURSOR_MODE_64_ARGB;
	if (size <= 128)
		return VLV_CURSOR_MODE_128_ARGB;
	return VLV_CURSOR_MODE_256_ARGB;
}


static inline uint32_t
valleyview_cursor_size_for_mode(uint32_t mode)
{
	switch (mode & VLV_CURSOR_MODE_MASK) {
		case VLV_CURSOR_MODE_64_ARGB:
			return 64;
		case VLV_CURSOR_MODE_128_ARGB:
			return 128;
		case VLV_CURSOR_MODE_256_ARGB:
			return 256;
		default:
			return 0;
	}
}


static inline bool
valleyview_cursor_encode_position(int32_t x, int32_t y, uint16_t hotX,
	uint16_t hotY, uint32_t& encoded)
{
	int64_t positionX = (int64_t)x - hotX;
	int64_t positionY = (int64_t)y - hotY;
	if (positionX < -(int64_t)VLV_CURSOR_X_MASK
		|| positionX > (int64_t)VLV_CURSOR_X_MASK
		|| positionY < -(int64_t)VLV_CURSOR_Y_MASK
		|| positionY > (int64_t)VLV_CURSOR_Y_MASK)
		return false;

	uint32_t posX = (uint32_t)(positionX < 0 ? -positionX : positionX);
	uint32_t posY = (uint32_t)(positionY < 0 ? -positionY : positionY);
	encoded = (posY << 16) | posX;
	if (positionX < 0)
		encoded |= VLV_CURSOR_X_SIGN;
	if (positionY < 0)
		encoded |= VLV_CURSOR_Y_SIGN;
	return true;
}


static inline bool
valleyview_cursor_align_surface_offset(uint64_t allocationOffset,
	uint64_t allocationSize, uint32_t& surfaceOffset)
{
	if (allocationOffset > UINT64_MAX - (VLV_CURSOR_ALIGNMENT - 1))
		return false;
	uint64_t alignedOffset = (allocationOffset + VLV_CURSOR_ALIGNMENT - 1)
		& ~((uint64_t)VLV_CURSOR_ALIGNMENT - 1);
	if (alignedOffset == 0)
		alignedOffset = VLV_CURSOR_ALIGNMENT;
	uint64_t padding = alignedOffset - allocationOffset;
	if (padding > allocationSize
		|| VLV_CURSOR_BYTES > allocationSize - padding
		|| alignedOffset > UINT32_MAX
		|| alignedOffset + VLV_CURSOR_BYTES > (uint64_t)UINT32_MAX + 1)
		return false;
	surfaceOffset = (uint32_t)alignedOffset;
	return true;
}


static inline bool
valleyview_cursor_validate_surface(uint64_t graphicsAddress,
	uint64_t allocationSize)
{
	return graphicsAddress != 0
		&& (graphicsAddress & (VLV_CURSOR_ALIGNMENT - 1)) == 0
		&& allocationSize >= VLV_CURSOR_BYTES
		&& graphicsAddress <= UINT32_MAX
		&& graphicsAddress + VLV_CURSOR_BYTES <= (uint64_t)UINT32_MAX + 1;
}

#endif // VALLEYVIEW_CURSOR_H
