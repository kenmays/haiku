/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable CPU fallback renderer for the RDNA4 accelerant.
 */
#ifndef HAIKU_AMDGPU_RDNA4_CPU_RENDERER_H
#define HAIKU_AMDGPU_RDNA4_CPU_RENDERER_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

enum class PixelFormat : uint8_t {
	RGBA8888,
	BGRA8888,
	BGRA8888Opaque
};

enum class RenderStatus : uint8_t {
	Ok,
	InvalidArgument,
	UnsupportedFormat
};

struct Rect {
	int64_t left;
	int64_t top;
	int64_t right;
	int64_t bottom;
};

struct Color {
	uint8_t red;
	uint8_t green;
	uint8_t blue;
	uint8_t alpha;
};

struct Surface {
	uint8_t* bits;
	uint32_t width;
	uint32_t height;
	size_t bytesPerRow;
	size_t bitsSize;
	PixelFormat format;
};

RenderStatus ValidateSurface(const Surface& surface);
RenderStatus FillRect(Surface& destination, Rect rect, Color color);
RenderStatus InvertRect(Surface& destination, Rect rect);
RenderStatus CopyRect(Surface& destination, int64_t destinationX,
	int64_t destinationY, const Surface& source, Rect sourceRect);
RenderStatus BlendRect(Surface& destination, int64_t destinationX,
	int64_t destinationY, const Surface& source, Rect sourceRect,
	uint8_t globalAlpha);
RenderStatus TransparentCopyRect(Surface& destination,
	int64_t destinationX, int64_t destinationY, const Surface& source,
	Rect sourceRect, Color transparentColor);

} // namespace amdgpu_rdna4

#endif
