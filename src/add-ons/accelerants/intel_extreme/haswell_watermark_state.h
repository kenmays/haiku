/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure Haswell Gen7.5 display watermark state calculation.
 */

#ifndef INTEL_HASWELL_WATERMARK_STATE_H
#define INTEL_HASWELL_WATERMARK_STATE_H

#include "haswell_watermark.h"


#define HASWELL_WATERMARK_MAX_PIPES 3


struct haswell_watermark_pipe_state {
	bool active;
	uint32 pixelRateKHz;
	uint32 htotal;
	uint32 pipeWidth;
	uint32 pipeHeight;
	uint32 panelFitterWidth;
	uint32 panelFitterHeight;
	bool progressiveFetchInterlace;
	uint32 primaryWidth;
	uint32 primaryBytesPerPixel;
	bool spriteEnabled;
	uint32 spriteWidth;
	uint32 spriteBytesPerPixel;
	bool cursorEnabled;
	uint32 cursorWidth;
	uint32 cursorBytesPerPixel;
	bool fbcEnabled;
};


struct haswell_watermark_configuration {
	haswell_watermark_pipe_state pipes[HASWELL_WATERMARK_MAX_PIPES];
	uint32 memoryLatencyRegisterValues[5];
	bool haswellAStep;
};


struct haswell_watermark_pipe_result {
	uint32 lineTimeEighthUs;
	uint32 primaryWM;
	uint32 spriteWM;
	uint32 cursorWM;
};


struct haswell_watermark_state_result {
	haswell_watermark_pipe_result pipes[HASWELL_WATERMARK_MAX_PIPES];
	uint32 activePipeCount;
	bool spriteEnabled;
	bool cursorEnabled;
	bool fbcEnabled;
	uint32 partition;
	haswell_watermark_lp_selection lowPowerSelection;
	uint32 lowPowerPrimary[3];
	uint32 lowPowerSprite[3];
	uint32 lowPowerCursor[3];
	uint32 lowPowerFBC[3];
};


/*
 * FBC watermark eligibility is a property of the LP levels that a candidate
 * will actually enable. A value at an unavailable/deeper level must not
 * disable FBC for a shallower, valid selection.
 */
static inline bool
haswell_low_power_fbc_fits_selection(
	const haswell_watermark_lp_selection& selection,
	const uint32 fbcValues[5], uint32 maximum)
{
	for (uint32 lp = 0; lp < 3; lp++) {
		if (selection.enabled[lp]
			&& fbcValues[selection.memoryLevel[lp]] > maximum) {
			return false;
		}
	}
	return true;
}


/*
 * Calculate the complete scalar watermark state for a proposed display
 * configuration. This routine performs no MMIO and does not mutate input.
 *
 * WM_PIPE values are retained per pipe. WM_LP values are consolidated using
 * the worst (largest) requirement across every active pipe and enabled
 * plane. FBC overflow disables FBC watermarking only; it does not invalidate
 * otherwise usable LP levels. An unsupported WM_PIPE value rejects the
 * configuration rather than being clamped.
 *
 * The caller must supply the actual post-modeset pipe/plane dimensions and
 * pixel clock, the correct Haswell stepping, and validated SSKPD values.
 */
static inline haswell_watermark_result
haswell_calculate_watermark_state(
	const haswell_watermark_configuration& configuration,
	haswell_watermark_state_result& state)
{
	state = {};

	uint32 latencies[5];
	// The caller supplies already-decoded raw SSKPD fields. WM0 is in
	// 0.1us units; WM1-WM4 are in 0.5us units for arithmetic.
	if (configuration.memoryLatencyRegisterValues[0] > 0xff
		|| configuration.memoryLatencyRegisterValues[1] > 0xff
		|| configuration.memoryLatencyRegisterValues[2] > 0xff
		|| configuration.memoryLatencyRegisterValues[3] > 0x1ff
		|| configuration.memoryLatencyRegisterValues[4] > 0x1ff) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}
	latencies[0] = configuration.memoryLatencyRegisterValues[0];
	latencies[1] = configuration.memoryLatencyRegisterValues[1] * 5;
	latencies[2] = configuration.memoryLatencyRegisterValues[2] * 5;
	latencies[3] = configuration.memoryLatencyRegisterValues[3] * 5;
	latencies[4] = configuration.memoryLatencyRegisterValues[4] * 5;

	uint32 primary[5] = {};
	uint32 sprite[5] = {};
	uint32 cursor[5] = {};
	uint32 fbc[5] = {};
	bool anyFBC = false;
	bool fbcArithmeticValid = true;

	for (uint32 pipeIndex = 0; pipeIndex < HASWELL_WATERMARK_MAX_PIPES;
			pipeIndex++) {
		const haswell_watermark_pipe_state& pipe
			= configuration.pipes[pipeIndex];
		if (!pipe.active)
			continue;

		state.activePipeCount++;
		if (pipe.pixelRateKHz == 0 || pipe.htotal == 0
			|| pipe.pipeWidth == 0 || pipe.pipeHeight == 0
			|| pipe.panelFitterWidth == 0 || pipe.panelFitterHeight == 0
			|| pipe.primaryWidth == 0 || pipe.primaryBytesPerPixel == 0) {
			return HASWELL_WATERMARK_INVALID_ARGUMENT;
		}

		uint32 adjustedRate;
		haswell_watermark_result result = haswell_adjust_watermark_pixel_rate(
			pipe.pixelRateKHz, pipe.pipeWidth, pipe.pipeHeight,
			pipe.panelFitterWidth, pipe.panelFitterHeight,
			pipe.progressiveFetchInterlace, adjustedRate);
		if (result != HASWELL_WATERMARK_OK)
			return result;

		haswell_watermark_pipe_result& pipeResult = state.pipes[pipeIndex];
		if (!haswell_compute_watermark_line_time(pipe.pixelRateKHz,
				pipe.htotal, pipeResult.lineTimeEighthUs)) {
			return HASWELL_WATERMARK_INVALID_ARGUMENT;
		}

		result = haswell_compute_primary_watermark(adjustedRate,
			pipe.htotal, pipe.primaryWidth, pipe.primaryBytesPerPixel,
			latencies[0], false, pipeResult.primaryWM);
		if (result != HASWELL_WATERMARK_OK)
			return result;
		if (pipeResult.primaryWM > 127)
			return HASWELL_WATERMARK_INVALID_ARGUMENT;

		if (pipe.spriteEnabled) {
			state.spriteEnabled = true;
			if (pipe.spriteWidth == 0 || pipe.spriteBytesPerPixel == 0)
				return HASWELL_WATERMARK_INVALID_ARGUMENT;
			haswell_sprite_watermark spriteWM;
			result = haswell_compute_sprite_watermark(adjustedRate,
				pipe.htotal, pipe.spriteWidth, pipe.spriteBytesPerPixel,
				latencies[0], spriteWM);
			if (result != HASWELL_WATERMARK_OK)
				return result;
			if (!haswell_sprite_watermark_fits_pipe(spriteWM))
				return HASWELL_WATERMARK_INVALID_ARGUMENT;
			pipeResult.spriteWM = spriteWM.selected;
		}

		if (pipe.cursorEnabled) {
			state.cursorEnabled = true;
			if (pipe.cursorWidth == 0 || pipe.cursorBytesPerPixel == 0)
				return HASWELL_WATERMARK_INVALID_ARGUMENT;
			result = haswell_compute_cursor_watermark(adjustedRate,
				pipe.htotal, pipe.cursorWidth, pipe.cursorBytesPerPixel,
				latencies[0], pipeResult.cursorWM);
			if (result != HASWELL_WATERMARK_OK)
				return result;
			if (pipeResult.cursorWM > 63)
				return HASWELL_WATERMARK_INVALID_ARGUMENT;
		}

		anyFBC = anyFBC || pipe.fbcEnabled;

		for (uint32 level = 0; level < 5; level++) {
			// A missing LP latency level makes that level unavailable, but
			// must not invalidate WM_PIPE or shallower LP levels.
			if (latencies[level] == 0)
				continue;

			uint32 primaryValue;
			result = haswell_compute_primary_watermark(adjustedRate,
				pipe.htotal, pipe.primaryWidth,
				pipe.primaryBytesPerPixel, latencies[level], true,
				primaryValue);
			if (result != HASWELL_WATERMARK_OK)
				return result;
			if (primaryValue > primary[level])
				primary[level] = primaryValue;

			if (pipe.spriteEnabled) {
				haswell_sprite_watermark spriteWM;
				result = haswell_compute_sprite_watermark(adjustedRate,
					pipe.htotal, pipe.spriteWidth,
					pipe.spriteBytesPerPixel, latencies[level], spriteWM);
				if (result != HASWELL_WATERMARK_OK)
					return result;
				if (spriteWM.selected > sprite[level])
					sprite[level] = spriteWM.selected;
			}

			if (pipe.cursorEnabled) {
				uint32 cursorValue;
				result = haswell_compute_cursor_watermark(adjustedRate,
					pipe.htotal, pipe.cursorWidth,
					pipe.cursorBytesPerPixel, latencies[level], cursorValue);
				if (result != HASWELL_WATERMARK_OK)
					return result;
				if (cursorValue > cursor[level])
					cursor[level] = cursorValue;
			}

			if (pipe.fbcEnabled && fbcArithmeticValid) {
				uint32 fbcValue;
				result = haswell_compute_fbc_watermark(primaryValue,
					pipe.primaryWidth, pipe.primaryBytesPerPixel, fbcValue);
				if (result != HASWELL_WATERMARK_OK) {
					// FBC is optional. Arithmetic or representability failure
					// disables FBC watermarking without discarding valid WM_LP.
					fbcArithmeticValid = false;
				} else if (fbcValue > fbc[level]) {
					fbc[level] = fbcValue;
				}
			}
		}
	}

	if (state.activePipeCount == 0)
		return HASWELL_WATERMARK_INVALID_ARGUMENT;

	bool fits12[5];
	bool fits56[5];
	haswell_watermark_maximums maximums12;
	haswell_watermark_maximums maximums56;
	if (!haswell_get_watermark_maximums(state.activePipeCount,
			state.spriteEnabled, HASWELL_WATERMARK_PARTITION_1_2,
			maximums12)
		|| !haswell_get_watermark_maximums(state.activePipeCount,
			state.spriteEnabled, HASWELL_WATERMARK_PARTITION_5_6,
			maximums56)) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	for (uint32 level = 0; level < 5; level++) {
		fits12[level] = latencies[level] != 0
			&& primary[level] <= maximums12.primary
			&& (!state.spriteEnabled || sprite[level] <= maximums12.sprite)
			&& (!state.cursorEnabled || cursor[level] <= maximums12.cursor);
		fits56[level] = latencies[level] != 0
			&& primary[level] <= maximums56.primary
			&& (!state.spriteEnabled || sprite[level] <= maximums56.sprite)
			&& (!state.cursorEnabled || cursor[level] <= maximums56.cursor);
	}

	haswell_watermark_lp_selection selection12 = {};
	haswell_watermark_lp_selection selection56 = {};
	bool valid12 = haswell_select_low_power_watermarks(fits12,
		configuration.memoryLatencyRegisterValues,
		configuration.haswellAStep, selection12);
	bool valid56 = false;
	if (state.activePipeCount == 1 && state.spriteEnabled) {
		valid56 = haswell_select_low_power_watermarks(fits56,
			configuration.memoryLatencyRegisterValues,
			configuration.haswellAStep, selection56);
	} else {
		selection56 = selection12;
	}

	bool fbcFits12 = anyFBC && fbcArithmeticValid
		&& haswell_low_power_fbc_fits_selection(selection12, fbc,
			maximums12.fbc);
	bool fbcFits56 = anyFBC && fbcArithmeticValid
		&& haswell_low_power_fbc_fits_selection(selection56, fbc,
			maximums56.fbc);

	if (!haswell_choose_watermark_partition(fits12, fits56,
			configuration.memoryLatencyRegisterValues,
			state.activePipeCount, state.spriteEnabled,
			configuration.haswellAStep, fbcFits12, fbcFits56,
			state.partition, state.lowPowerSelection)) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	bool selectedFBCFits = state.partition
		== HASWELL_WATERMARK_PARTITION_5_6 ? fbcFits56 : fbcFits12;
	state.fbcEnabled = anyFBC && selectedFBCFits
		&& haswell_low_power_highest_enabled_level(
			state.lowPowerSelection) != 0;
	for (uint32 lp = 0; lp < 3; lp++) {
		if (!state.lowPowerSelection.enabled[lp])
			continue;
		uint32 level = state.lowPowerSelection.memoryLevel[lp];
		state.lowPowerPrimary[lp] = primary[level];
		state.lowPowerSprite[lp] = state.spriteEnabled ? sprite[level] : 0;
		state.lowPowerCursor[lp] = state.cursorEnabled ? cursor[level] : 0;
		state.lowPowerFBC[lp] = state.fbcEnabled ? fbc[level] : 0;
	}

	return HASWELL_WATERMARK_OK;
}

#endif // INTEL_HASWELL_WATERMARK_STATE_H
