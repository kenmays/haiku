/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_BLT_VALIDATION_H
#define HASWELL_BLT_VALIDATION_H


#include <SupportDefs.h>


struct haswell_blt_surface {
	uint32 bits_per_pixel;
	uint32 virtual_width;
	uint32 virtual_height;
	uint32 pitch;
	uint32 frame_buffer_offset;
	uint32 graphics_memory_size;
};


inline bool
haswell_blt_surface_is_valid(const haswell_blt_surface& surface)
{
	uint32 bytesPerPixel;
	switch (surface.bits_per_pixel) {
		case 8:
			bytesPerPixel = 1;
			break;
		case 16:
			bytesPerPixel = 2;
			break;
		case 32:
			bytesPerPixel = 4;
			break;
		default:
			return false;
	}

	if (surface.virtual_width == 0 || surface.virtual_height == 0
		|| surface.pitch == 0 || surface.pitch > 32768
		|| (surface.pitch & 3) != 0
		|| (surface.frame_buffer_offset & (bytesPerPixel - 1)) != 0
		|| (uint64)surface.virtual_width * bytesPerPixel > surface.pitch) {
		return false;
	}

	uint64 surfaceSize = (uint64)surface.pitch * surface.virtual_height;
	uint64 surfaceEnd = (uint64)surface.frame_buffer_offset + surfaceSize;
	return surfaceEnd <= surface.graphics_memory_size;
}


inline bool
haswell_blt_rectangle_is_valid(const haswell_blt_surface& surface,
	uint16 left, uint16 top, uint16 right, uint16 bottom)
{
	if (!haswell_blt_surface_is_valid(surface) || left > right || top > bottom)
		return false;

	uint32 exclusiveRight = (uint32)right + 1;
	uint32 exclusiveBottom = (uint32)bottom + 1;
	return exclusiveRight <= 0xffff && exclusiveBottom <= 0xffff
		&& exclusiveRight <= surface.virtual_width
		&& exclusiveBottom <= surface.virtual_height;
}


inline bool
haswell_blt_copy_is_valid(const haswell_blt_surface& surface,
	uint16 sourceLeft, uint16 sourceTop, uint16 destLeft, uint16 destTop,
	uint16 width, uint16 height)
{
	if (!haswell_blt_surface_is_valid(surface))
		return false;

	uint32 copyWidth = (uint32)width + 1;
	uint32 copyHeight = (uint32)height + 1;
	uint32 sourceRight = (uint32)sourceLeft + copyWidth;
	uint32 sourceBottom = (uint32)sourceTop + copyHeight;
	uint32 destRight = (uint32)destLeft + copyWidth;
	uint32 destBottom = (uint32)destTop + copyHeight;

	if (sourceRight > 0xffff || sourceBottom > 0xffff
		|| destRight > 0xffff || destBottom > 0xffff
		|| sourceRight > surface.virtual_width
		|| sourceBottom > surface.virtual_height
		|| destRight > surface.virtual_width
		|| destBottom > surface.virtual_height) {
		return false;
	}

	// The XY_SRC_COPY_BLT command determines the safe X/Y traversal
	// direction when the source and destination base addresses match.
	// Haswell PRM Vol. 10, "When the Source and Destination Locations
	// Overlap" (pp. 19-21, 43) documents this hardware behavior.
	//
	// There is also a separate cache-coherency restriction: for overlapping
	// linear surfaces, source and destination base addresses must be equal
	// and both pitches must be multiples of 64 bytes (PRM Vol. 10, p. 40).
	// This driver emits both operands from the same framebuffer base and
	// pitch, so enforce the pitch requirement here.
	bool overlaps = sourceLeft < destRight && destLeft < sourceRight
		&& sourceTop < destBottom && destTop < sourceBottom;
	if (overlaps && (surface.pitch & 63) != 0)
		return false;

	return true;
}


#endif	// HASWELL_BLT_VALIDATION_H
