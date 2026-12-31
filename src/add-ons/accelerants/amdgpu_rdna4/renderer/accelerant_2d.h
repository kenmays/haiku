/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable adapters for Haiku accelerant 2D hook parameter conventions.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ACCELERANT_2D_H
#define HAIKU_AMDGPU_RDNA4_ACCELERANT_2D_H

#include "cpu_renderer.h"

namespace amdgpu_rdna4 {

struct Rdna4FillRectParams {
	uint16_t left;
	uint16_t top;
	uint16_t right;
	uint16_t bottom;
};

struct Rdna4BlitParams {
	uint16_t srcLeft;
	uint16_t srcTop;
	uint16_t destLeft;
	uint16_t destTop;
	uint16_t widthMinusOne;
	uint16_t heightMinusOne;
};

Color UnpackHaikuAccelerantColor(uint32_t color);

RenderStatus FillRectangleList(Surface& surface, uint32_t color,
	const Rdna4FillRectParams* rectangles, uint32_t count);
RenderStatus InvertRectangleList(Surface& surface,
	const Rdna4FillRectParams* rectangles, uint32_t count);
RenderStatus ScreenToScreenBlitList(Surface& surface,
	const Rdna4BlitParams* blits, uint32_t count);
RenderStatus TransparentBlitList(Surface& surface, uint32_t transparentColor,
	const Rdna4BlitParams* blits, uint32_t count);
RenderStatus FillSpanList(Surface& surface, uint32_t color,
	const uint16_t* spans, uint32_t count);

} // namespace amdgpu_rdna4

#endif
