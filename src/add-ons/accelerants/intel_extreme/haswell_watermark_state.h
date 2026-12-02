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
	if (!haswell_decode_watermark_latencies(
			((uint64)configuration.memoryLatencyRegisterValues[0]
				<< 56)
				| ((uint64)configuration.memoryLatencyRegisterValues[1]
					<< 4)
				| ((uint64)configuration.memoryLatencyRegisterValues[2]
					<< 12)
				| ((uint64)configuration.memoryLatencyRegisterValues[3]
					<< 20)
				| ((uint64)configuration.memoryLatencyRegisterValues[4]
					<< 32), latencies)) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	// The raw register values are retained for the WM_LP latency fields.
	// Arithmetic values are derived directly from the raw fields below.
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
			uint32 value;
			result = haswell_compute_primary_watermark(adjustedRate,
				pipe.htotal, pipe.primaryWidth,
				pipe.primaryBytesPerPixel, latencies[level], true, value);
			if (result != HASWELL_WATERMARK_OK)
				return result;
			if (value > primary[level])
				primary[level] = value;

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
				result = haswell_compute_cursor_watermark(adjustedRate,
					pipe.htotal, pipe.cursorWidth,
					pipe.cursorBytesPerPixel, latencies[level], value);
				if (result != HASWELL_WATERMARK_OK)
					return result;
				if (value > cursor[level])
					cursor[level] = value;
			}

			if (pipe.fbcEnabled) {
				result = haswell_compute_fbc_watermark(value,
					pipe.primaryWidth, pipe.primaryBytesPerPixel, value);
				if (result != HASWELL_WATERMARK_OK)
					return result;
				if (value > fbc[level])
					fbc[level] = value;
			}
		}
	}

	if (state.activePipeCount == 0)
		return HASWELL_WATERMARK_INVALID_ARGUMENT;

	bool fits12[5];
	bool fits56[5];
	bool fbcFits = anyFBC;
	for (uint32 level = 0; level < 5; level++) {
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

		fits12[level] = primary[level] <= maximums12.primary
			&& (!state.spriteEnabled || sprite[level] <= maximums12.sprite)
			&& (!state.cursorEnabled || cursor[level] <= maximums12.cursor);
		fits56[level] = primary[level] <= maximums56.primary
			&& (!state.spriteEnabled || sprite[level] <= maximums56.sprite)
			&& (!state.cursorEnabled || cursor[level] <= maximums56.cursor);

		if (fbc[level] > maximums12.fbc
			|| fbc[level] > maximums56.fbc) {
			fbcFits = false;
		}
	}

	if (!haswell_choose_watermark_partition(fits12, fits56,
			configuration.memoryLatencyRegisterValues,
			state.activePipeCount, state.spriteEnabled,
			configuration.haswellAStep, fbcFits, fbcFits,
			state.partition, state.lowPowerSelection)) {
		return HASWELL_WATERMARK_INVALID_ARGUMENT;
	}

	state.fbcEnabled = anyFBC && fbcFits;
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
