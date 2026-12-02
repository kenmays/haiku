/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure Haswell Gen7.5 sprite watermark arithmetic.
 */

#ifndef INTEL_HASWELL_WATERMARK_H
#define INTEL_HASWELL_WATERMARK_H

#include <SupportDefs.h>


enum haswell_watermark_result {
	HASWELL_WATERMARK_OK = 0,
	HASWELL_WATERMARK_INVALID_ARGUMENT,
	HASWELL_WATERMARK_OVERFLOW
};


struct haswell_sprite_watermark {
	uint32 method1;
	uint32 method2;
	uint32 selected;
};


/*
 * Calculate the Haswell sprite watermark in 64-byte cache-line units.
 *
 * pixelRateKHz is the already-adjusted display pixel rate. The caller must
 * apply the Haswell PRM's progressive-fetch/interlace and panel-fitter
 * downscale adjustments before calling this helper.
 *
 * memoryLatencyTenthUs is the memory latency in 0.1 microsecond units, as
 * extracted from the appropriate SSKPD field. htotal is the pipe horizontal
 * total; sourceWidth is the sprite source width in pixels.
 *
 * Haswell Volume 11b requires min(Method 1, Method 2) for sprite WM_PIPE and
 * WM_LP* calculations:
 *   M1 = ceil(pixel_rate_kHz * cpp * latency_0.1us / 640000) + 2
 *   line_time_us = htotal * 1000 / pixel_rate_kHz
 *   lines = floor(latency_0.1us * pixel_rate_kHz
 *       / (10000 * htotal)) + 1
 *   M2 = ceil(lines * source_width * cpp / 64) + 2
 *
 * This helper does not select memory levels, check WM_MISC partitioning,
 * program registers, or calculate the primary/cursor plane values.
 */
static inline bool
haswell_watermark_multiply(uint64 left, uint64 right, uint64& result)
{
	const uint64 maxValue = ~(uint64)0;
	if (right != 0 && left > maxValue / right)
		return false;
	result = left * right;
	return true;
}


static inline uint64
haswell_watermark_ceil_divide(uint64 numerator, uint64 denominator)
{
	return numerator / denominator + (numerator % denominator != 0 ? 1 : 0);
}


static inline haswell_watermark_result
haswell_compute_sprite_watermark(uint32 pixelRateKHz, uint32 htotal,
	uint32 sourceWidth, uint32 bytesPerPixel, uint32 memoryLatencyTenthUs,
	haswell_sprite_watermark& watermark)
{
	if (pixelRateKHz == 0 || htotal == 0 || sourceWidth == 0
		|| bytesPerPixel == 0 || memoryLatencyTenthUs == 0) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	uint64 intermediate;
	if (!haswell_watermark_multiply(pixelRateKHz, bytesPerPixel,
			intermediate)
		|| !haswell_watermark_multiply(intermediate,
			memoryLatencyTenthUs, intermediate)) {
		return HASWELL_WATERMARK_OVERFLOW;
	}

	uint64 method1 = haswell_watermark_ceil_divide(intermediate, 640000)
		+ 2;

	uint64 method2Numerator;
	uint64 method2Denominator;
	if (!haswell_watermark_multiply(pixelRateKHz,
			memoryLatencyTenthUs, method2Numerator)
		|| !haswell_watermark_multiply(htotal, 10000,
			method2Denominator)) {
		return HASWELL_WATERMARK_OVERFLOW;
	}

	uint64 lines = method2Numerator / method2Denominator + 1;
	uint64 method2Bytes;
	if (!haswell_watermark_multiply(lines, sourceWidth, method2Bytes)
		|| !haswell_watermark_multiply(method2Bytes, bytesPerPixel,
			method2Bytes)) {
		return HASWELL_WATERMARK_OVERFLOW;
	}

	uint64 method2 = haswell_watermark_ceil_divide(method2Bytes, 64) + 2;
	if (method1 > 0xffffffffULL || method2 > 0xffffffffULL)
		return HASWELL_WATERMARK_OVERFLOW;

	watermark.method1 = (uint32)method1;
	watermark.method2 = (uint32)method2;
	watermark.selected = (uint32)(method1 < method2 ? method1 : method2);
	return HASWELL_WATERMARK_OK;
}


/*
 * Haswell WM_PIPE sprite maximum is 127. Exceeding it means the mode cannot
 * be supported; callers must reject the configuration, never clamp it.
 */
static inline bool
haswell_sprite_watermark_fits_pipe(haswell_sprite_watermark watermark)
{
	return watermark.selected <= 127;
}

#endif // INTEL_HASWELL_WATERMARK_H
