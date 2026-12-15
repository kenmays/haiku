/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_CPU_RASTER_H
#define HASWELL_CPU_RASTER_H

#include <SupportDefs.h>
#include <string.h>

#include "haswell_blt_validation.h"


// Synchronous CPU implementation of the supported linear-framebuffer 2D
// operations. Coordinates are inclusive, matching Haiku's accelerant ABI.


// CPU raster validation is deliberately independent of Intel BLT command
// restrictions. A software surface needs a valid linear byte pitch and a
// bounded allocation; it does not inherit hardware BLT pitch limits or the
// command engine's DWORD pitch alignment requirement.
inline bool
haswell_cpu_surface_is_valid(const haswell_blt_surface& surface)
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
		|| surface.pitch == 0
		|| (surface.pitch % bytesPerPixel) != 0
		|| (surface.frame_buffer_offset % bytesPerPixel) != 0
		|| (uint64)surface.virtual_width * bytesPerPixel > surface.pitch) {
		return false;
	}

	uint64 surfaceSize = (uint64)surface.pitch * surface.virtual_height;
	uint64 surfaceEnd = (uint64)surface.frame_buffer_offset + surfaceSize;
	return surfaceEnd <= surface.graphics_memory_size;
}

inline bool
haswell_cpu_rectangle_is_valid(const haswell_blt_surface& surface,
	uint32 left, uint32 top, uint32 right, uint32 bottom)
{
	return haswell_cpu_surface_is_valid(surface) && left <= right && top <= bottom
		&& right < surface.virtual_width
		&& bottom < surface.virtual_height;
}


inline bool
haswell_cpu_copy_is_valid(const haswell_blt_surface& surface,
	uint16 sourceLeft, uint16 sourceTop, uint16 destLeft, uint16 destTop,
	uint16 width, uint16 height)
{
	uint32 copyWidth = (uint32)width + 1;
	uint32 copyHeight = (uint32)height + 1;
	return haswell_cpu_rectangle_is_valid(surface, sourceLeft, sourceTop,
		sourceLeft + copyWidth - 1, sourceTop + copyHeight - 1)
		&& haswell_cpu_rectangle_is_valid(surface, destLeft, destTop,
			destLeft + copyWidth - 1, destTop + copyHeight - 1);
}
inline bool
haswell_cpu_blit_rect(const haswell_blt_surface& surface, uint8* frameBuffer,
	uint32 bytesPerPixel, uint16 sourceLeft, uint16 sourceTop,
	uint16 destLeft, uint16 destTop, uint16 width, uint16 height)
{
	if (frameBuffer == NULL
		|| bytesPerPixel != (surface.bits_per_pixel + 7) / 8
		|| (bytesPerPixel != 1 && bytesPerPixel != 2 && bytesPerPixel != 4)
		|| !haswell_cpu_surface_is_valid(surface)
		|| !haswell_cpu_copy_is_valid(surface, sourceLeft, sourceTop,
			destLeft, destTop, width, height)) {
		return false;
	}

	uint32 rowBytes = ((uint32)width + 1) * bytesPerPixel;
	uint32 rows = (uint32)height + 1;
	uint8* source = frameBuffer + (uint32)sourceTop * surface.pitch
		+ (uint32)sourceLeft * bytesPerPixel;
	uint8* destination = frameBuffer + (uint32)destTop * surface.pitch
		+ (uint32)destLeft * bytesPerPixel;

	// memmove handles horizontal overlap. Reverse row order for downward
	// vertical overlap so source rows are consumed before being overwritten.
	if (destTop > sourceTop && destTop < (uint32)sourceTop + rows) {
		for (uint32 row = rows; row-- > 0;) {
			memmove(destination + row * surface.pitch,
				source + row * surface.pitch, rowBytes);
		}
	} else {
		for (uint32 row = 0; row < rows; row++) {
			memmove(destination + row * surface.pitch,
				source + row * surface.pitch, rowBytes);
		}
	}

	return true;
}


inline bool
haswell_cpu_fill_rect(const haswell_blt_surface& surface, uint8* frameBuffer,
	uint32 bytesPerPixel, uint16 left, uint16 top, uint16 right,
	uint16 bottom, uint32 color, bool invert)
{
	if (frameBuffer == NULL
		|| bytesPerPixel != (surface.bits_per_pixel + 7) / 8
		|| (bytesPerPixel != 1 && bytesPerPixel != 2 && bytesPerPixel != 4)
		|| ((addr_t)frameBuffer & (bytesPerPixel - 1)) != 0
		|| !haswell_cpu_surface_is_valid(surface)
		|| !haswell_cpu_rectangle_is_valid(surface, left, top, right, bottom)) {
		return false;
	}

	uint8* row = frameBuffer + (uint32)top * surface.pitch
		+ (uint32)left * bytesPerPixel;
	uint32 width = (uint32)right - left + 1;
	for (uint32 y = top; y <= bottom; y++) {
		if (bytesPerPixel == 1) {
			uint8* pixel = (uint8*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? (uint8)~pixel[x] : (uint8)color;
		} else if (bytesPerPixel == 2) {
			uint16* pixel = (uint16*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? (uint16)~pixel[x] : (uint16)color;
		} else {
			uint32* pixel = (uint32*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? ~pixel[x] : color;
		}
		row += surface.pitch;
	}

	return true;
}

#endif // HASWELL_CPU_RASTER_H
