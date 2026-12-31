/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku color-space to portable renderer format mapping.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_FORMAT_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_FORMAT_H

#include "cpu_renderer.h"

#include <stdint.h>

namespace amdgpu_rdna4 {

// Values from headers/os/interface/GraphicsDefs.h. Keeping these numeric
// values here avoids a Haiku headers dependency in the portable test target.
static const uint32_t kHaikuRgb32 = 0x0008;
static const uint32_t kHaikuRgba32 = 0x2008;

bool PixelFormatForHaikuColorSpace(uint32_t colorSpace,
	PixelFormat* format);

} // namespace amdgpu_rdna4

#endif
