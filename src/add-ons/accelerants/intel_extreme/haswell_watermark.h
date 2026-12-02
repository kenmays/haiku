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


struct haswell_watermark_methods {
	uint32 method1;
	uint32 method2;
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
 * The method helper returns both raw results; plane-specific helpers below
 * apply primary, sprite, cursor, and FBC selection rules. No helper selects
 * memory levels, checks WM_MISC partitioning, or programs registers.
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



static inline uint64
haswell_watermark_gcd(uint64 left, uint64 right)
{
	while (right != 0) {
		uint64 remainder = left % right;
		left = right;
		right = remainder;
	}
	return left;
}


/*
 * Apply the Haswell Volume 11b pixel-rate adjustments without intermediate
 * truncation. PF-ID doubles the rate. Panel-fitter downscale multiplies by
 * max(pipe source, fitter window) / fitter window independently for each
 * dimension; upscaling never reduces the rate below the base rate.
 */
static inline haswell_watermark_result
haswell_adjust_watermark_pixel_rate(uint32 basePixelRateKHz,
	uint32 pipeWidth, uint32 pipeHeight, uint32 fitterWidth,
	uint32 fitterHeight, bool progressiveFetchInterlace,
	uint32& adjustedPixelRateKHz)
{
	if (basePixelRateKHz == 0 || pipeWidth == 0 || pipeHeight == 0
		|| fitterWidth == 0 || fitterHeight == 0) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	uint64 numerator[4] = {
		basePixelRateKHz,
		pipeWidth > fitterWidth ? pipeWidth : 1,
		pipeHeight > fitterHeight ? pipeHeight : 1,
		progressiveFetchInterlace ? 2 : 1
	};
	uint64 denominator[2] = {
		pipeWidth > fitterWidth ? fitterWidth : 1,
		pipeHeight > fitterHeight ? fitterHeight : 1
	};

	// Reduce the rational factors before multiplying so ordinary display
	// timing values remain exact without requiring compiler-specific 128-bit
	// integer support.
	for (uint32 i = 0; i < 4; i++) {
		for (uint32 j = 0; j < 2; j++) {
			uint64 divisor = haswell_watermark_gcd(numerator[i],
				denominator[j]);
			numerator[i] /= divisor;
			denominator[j] /= divisor;
		}
	}

	uint64 rateNumerator = 1;
	for (uint32 i = 0; i < 4; i++) {
		if (!haswell_watermark_multiply(rateNumerator, numerator[i],
				rateNumerator)) {
			return HASWELL_WATERMARK_OVERFLOW;
		}
	}

	uint64 rateDenominator;
	if (!haswell_watermark_multiply(denominator[0], denominator[1],
			rateDenominator) || rateDenominator == 0) {
		return HASWELL_WATERMARK_OVERFLOW;
	}

	uint64 adjustedRate = haswell_watermark_ceil_divide(rateNumerator,
		rateDenominator);
	if (adjustedRate == 0 || adjustedRate > 0xffffffffULL)
		return HASWELL_WATERMARK_OVERFLOW;

	adjustedPixelRateKHz = (uint32)adjustedRate;
	return HASWELL_WATERMARK_OK;
}


/*
 * WM_LINETIME is expressed in 0.125 microsecond units. Unlike the
 * watermark calculation rate, this uses the unadjusted pipe pixel rate:
 * PF-ID and panel-fitter downscale do not alter the line-time register.
 * The Haswell i915 implementation rounds to nearest, matching the PRM's
 * line-time encoding. A caller handling multiple refresh rates must use
 * the smallest resulting line time.
 */
static inline bool
haswell_compute_watermark_line_time(uint32 pixelRateKHz, uint32 htotal,
	uint32& lineTimeEighthUs)
{
	if (pixelRateKHz == 0 || htotal == 0)
		return false;

	uint64 numerator = (uint64)htotal * 8000;
	uint64 value = (numerator + pixelRateKHz / 2) / pixelRateKHz;
	if (value == 0 || value > 0x1ff)
		return false;

	lineTimeEighthUs = (uint32)value;
	return true;
}


/*
 * Decode the raw SSKPD values used in the WM_LP latency register field.
 * These are not the 0.1us calculation values: WM1-WM4 remain in their
 * native 0.5us units here, as required by the WM_LP register mapping.
 */
static inline bool
haswell_decode_watermark_latency_register_values(uint64 sskpd,
	uint32 values[5])
{
	if (values == NULL)
		return false;

	uint32 newWM0 = (uint32)((sskpd >> 56) & 0xff);
	values[0] = newWM0 != 0 ? newWM0 : (uint32)(sskpd & 0xf);
	values[1] = (uint32)((sskpd >> 4) & 0xff);
	values[2] = (uint32)((sskpd >> 12) & 0xff);
	values[3] = (uint32)((sskpd >> 20) & 0x1ff);
	values[4] = (uint32)((sskpd >> 32) & 0x1ff);
	return true;
}


/*
 * Decode SSKPD memory latencies into 0.1 microsecond units:
 * WM0 uses New WM0 [63:56] when nonzero, otherwise Old WM0 [3:0].
 * WM1 [11:4], WM2 [19:12], WM3 [28:20], and WM4 [40:32] are
 * encoded in 0.5 microsecond units.
 */
static inline bool
haswell_decode_watermark_latencies(uint64 sskpd, uint32 latencies[5])
{
	if (latencies == NULL)
		return false;

	uint32 newWM0 = (uint32)((sskpd >> 56) & 0xff);
	uint32 oldWM0 = (uint32)(sskpd & 0xf);
	latencies[0] = newWM0 != 0 ? newWM0 : oldWM0;
	latencies[1] = (uint32)((sskpd >> 4) & 0xff) * 5;
	latencies[2] = (uint32)((sskpd >> 12) & 0xff) * 5;
	latencies[3] = (uint32)((sskpd >> 20) & 0x1ff) * 5;
	latencies[4] = (uint32)((sskpd >> 32) & 0x1ff) * 5;
	return true;
}


static inline haswell_watermark_result
haswell_compute_watermark_methods(uint32 pixelRateKHz, uint32 htotal,
	uint32 sourceWidth, uint32 bytesPerPixel, uint32 memoryLatencyTenthUs,
	haswell_watermark_methods& methods)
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

	methods.method1 = (uint32)method1;
	methods.method2 = (uint32)method2;
	return HASWELL_WATERMARK_OK;
}


static inline haswell_watermark_result
haswell_compute_primary_watermark(uint32 pixelRateKHz, uint32 htotal,
	uint32 sourceWidth, uint32 bytesPerPixel, uint32 memoryLatencyTenthUs,
	bool lowPower, uint32& watermark)
{
	haswell_watermark_methods methods;
	haswell_watermark_result result = haswell_compute_watermark_methods(
		pixelRateKHz, htotal, sourceWidth, bytesPerPixel,
		memoryLatencyTenthUs, methods);
	if (result != HASWELL_WATERMARK_OK)
		return result;

	watermark = lowPower && methods.method2 < methods.method1
		? methods.method2 : methods.method1;
	return HASWELL_WATERMARK_OK;
}


static inline haswell_watermark_result
haswell_compute_cursor_watermark(uint32 pixelRateKHz, uint32 htotal,
	uint32 sourceWidth, uint32 bytesPerPixel, uint32 memoryLatencyTenthUs,
	uint32& watermark)
{
	haswell_watermark_methods methods;
	haswell_watermark_result result = haswell_compute_watermark_methods(
		pixelRateKHz, htotal, sourceWidth, bytesPerPixel,
		memoryLatencyTenthUs, methods);
	if (result != HASWELL_WATERMARK_OK)
		return result;

	watermark = methods.method2;
	return HASWELL_WATERMARK_OK;
}


static inline haswell_watermark_result
haswell_compute_fbc_watermark(uint32 primaryWatermark, uint32 sourceWidth,
	uint32 bytesPerPixel, uint32& watermark)
{
	if (sourceWidth == 0 || bytesPerPixel == 0)
		return HASWELL_WATERMARK_INVALID_ARGUMENT;

	uint64 numerator;
	uint64 denominator;
	if (!haswell_watermark_multiply(primaryWatermark, 64, numerator)
		|| !haswell_watermark_multiply(sourceWidth, bytesPerPixel,
			denominator)
		|| denominator == 0) {
		return HASWELL_WATERMARK_OVERFLOW;
	}

	uint64 value = haswell_watermark_ceil_divide(numerator, denominator)
		+ 2;
	if (value > 0xffffffffULL)
		return HASWELL_WATERMARK_OVERFLOW;

	watermark = (uint32)value;
	return HASWELL_WATERMARK_OK;
}


static inline haswell_watermark_result
haswell_compute_sprite_watermark(uint32 pixelRateKHz, uint32 htotal,
	uint32 sourceWidth, uint32 bytesPerPixel, uint32 memoryLatencyTenthUs,
	haswell_sprite_watermark& watermark)
{
	haswell_watermark_methods methods;
	haswell_watermark_result result = haswell_compute_watermark_methods(
		pixelRateKHz, htotal, sourceWidth, bytesPerPixel,
		memoryLatencyTenthUs, methods);
	if (result != HASWELL_WATERMARK_OK)
		return result;

	watermark.method1 = methods.method1;
	watermark.method2 = methods.method2;
	watermark.selected = methods.method1 < methods.method2
		? methods.method1 : methods.method2;
	return HASWELL_WATERMARK_OK;
}


struct haswell_watermark_lp_selection {
	bool enabled[3];
	uint8 memoryLevel[3];
	uint8 latencyField[3];
};


/*
 * Apply the Haswell Volume 11b level-to-register mapping. levelFits[] must
 * already reflect the selected WM_MISC partition and the worst value across
 * all enabled pipes and all primary/sprite/cursor planes. Return false when
 * WM_PIPE level 0 cannot fit; LP levels are enabled strictly bottom-up.
 *
 * memoryLatencyRegisterValues contains raw SSKPD fields, not the converted
 * 0.1us arithmetic values. Haswell A-step stores the raw selected value;
 * B-step and later store twice that value in the 7-bit WM_LP latency field.
 */
static inline bool
haswell_select_low_power_watermarks(const bool levelFits[5],
	const uint32 memoryLatencyRegisterValues[5], bool haswellAStep,
	haswell_watermark_lp_selection& selection)
{
	if (levelFits == NULL || memoryLatencyRegisterValues == NULL
		|| !levelFits[0]) {
		return false;
	}

	for (uint32 i = 0; i < 3; i++) {
		selection.enabled[i] = false;
		selection.memoryLevel[i] = 0;
		selection.latencyField[i] = 0;
	}

	if (!levelFits[1] || memoryLatencyRegisterValues[1] == 0)
		return true;

	uint32 latencyField = memoryLatencyRegisterValues[1]
		* (haswellAStep ? 1 : 2);
	if (latencyField > 0x7f)
		return true;

	selection.enabled[0] = true;
	selection.memoryLevel[0] = 1;
	selection.latencyField[0] = (uint8)latencyField;

	uint32 level4Field = memoryLatencyRegisterValues[4]
		* (haswellAStep ? 1 : 2);
	bool level4Fits = levelFits[4]
		&& memoryLatencyRegisterValues[4] != 0 && level4Field <= 0x7f;
	uint32 level2 = level4Fits ? 3 : 2;
	if (!levelFits[level2] || memoryLatencyRegisterValues[level2] == 0)
		return true;

	latencyField = memoryLatencyRegisterValues[level2]
		* (haswellAStep ? 1 : 2);
	if (latencyField > 0x7f)
		return true;

	selection.enabled[1] = true;
	selection.memoryLevel[1] = (uint8)level2;
	selection.latencyField[1] = (uint8)latencyField;

	uint32 level3 = level4Fits ? 4 : 3;
	if (!levelFits[level3] || memoryLatencyRegisterValues[level3] == 0)
		return true;

	latencyField = memoryLatencyRegisterValues[level3]
		* (haswellAStep ? 1 : 2);
	if (latencyField > 0x7f)
		return true;

	selection.enabled[2] = true;
	selection.memoryLevel[2] = (uint8)level3;
	selection.latencyField[2] = (uint8)latencyField;
	return true;
}


enum haswell_watermark_partition {
	HASWELL_WATERMARK_PARTITION_1_2 = 0,
	HASWELL_WATERMARK_PARTITION_5_6 = 1
};


static inline uint32
haswell_low_power_highest_enabled_level(
	const haswell_watermark_lp_selection& selection)
{
	for (int32 i = 2; i >= 0; i--) {
		if (selection.enabled[i])
			return (uint32)i + 1;
	}
	return 0;
}


/*
 * Evaluate both Haswell single-pipe sprite buffer partitions and select the
 * result with the deepest enabled LP level. On a tie prefer the candidate
 * retaining FBC watermarks; if still tied, prefer the 1:2 partition, matching
 * the upstream Haswell i915 result selection.
 */
static inline bool
haswell_choose_watermark_partition(const bool levelFits12[5],
	const bool levelFits56[5], const uint32 memoryLatencyRegisterValues[5],
	uint32 activePipeCount, bool spriteEnabled, bool haswellAStep,
	bool fbcWatermarkEnabled12, bool fbcWatermarkEnabled56,
	uint32& selectedPartition,
	haswell_watermark_lp_selection& selectedSelection)
{
	if (activePipeCount == 0 || activePipeCount > 3)
		return false;

	haswell_watermark_lp_selection selection12 = {};
	haswell_watermark_lp_selection selection56 = {};
	bool valid12 = haswell_select_low_power_watermarks(levelFits12,
		memoryLatencyRegisterValues, haswellAStep, selection12);
	bool valid56 = false;
	if (activePipeCount == 1 && spriteEnabled) {
		valid56 = haswell_select_low_power_watermarks(levelFits56,
			memoryLatencyRegisterValues, haswellAStep, selection56);
	} else {
		selection56 = selection12;
	}

	if (!valid12 && !valid56)
		return false;

	if (!valid12) {
		selectedPartition = HASWELL_WATERMARK_PARTITION_5_6;
		selectedSelection = selection56;
		return true;
	}
	if (!valid56) {
		selectedPartition = HASWELL_WATERMARK_PARTITION_1_2;
		selectedSelection = selection12;
		return true;
	}

	uint32 level12 = haswell_low_power_highest_enabled_level(selection12);
	uint32 level56 = haswell_low_power_highest_enabled_level(selection56);
	if (level56 > level12 || (level56 == level12
		&& fbcWatermarkEnabled56 && !fbcWatermarkEnabled12)) {
		selectedPartition = HASWELL_WATERMARK_PARTITION_5_6;
		selectedSelection = selection56;
	} else {
		selectedPartition = HASWELL_WATERMARK_PARTITION_1_2;
		selectedSelection = selection12;
	}
	return true;
}


struct haswell_watermark_maximums {
	uint32 primary;
	uint32 sprite;
	uint32 cursor;
	uint32 fbc;
};


/*
 * Return the Haswell Volume 11b LP watermark maxima for active-pipe count,
 * sprite enable state, and WM_MISC data-buffer partition.
 */
static inline bool
haswell_get_watermark_maximums(uint32 activePipeCount, bool spriteEnabled,
	uint32 partition, haswell_watermark_maximums& maximums)
{
	if (activePipeCount == 0 || activePipeCount > 3
		|| partition > HASWELL_WATERMARK_PARTITION_5_6) {
		return false;
	}

	maximums.fbc = 15;
	if (activePipeCount == 1) {
		maximums.cursor = 255;
		if (!spriteEnabled) {
			maximums.primary = 768;
			maximums.sprite = 0;
		} else if (partition == HASWELL_WATERMARK_PARTITION_1_2) {
			maximums.primary = 384;
			maximums.sprite = 384;
		} else {
			maximums.primary = 128;
			maximums.sprite = 640;
		}
	} else {
		maximums.cursor = 64;
		if (!spriteEnabled) {
			maximums.primary = 256;
			maximums.sprite = 0;
		} else {
			maximums.primary = 128;
			maximums.sprite = 128;
		}
	}
	return true;
}


static inline bool
haswell_watermark_fits_maximum(uint32 value, uint32 maximum)
{
	return value <= maximum;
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
