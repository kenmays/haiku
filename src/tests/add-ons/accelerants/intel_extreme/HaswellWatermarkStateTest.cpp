/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_watermark_state.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


static void
set_pipe(haswell_watermark_pipe_state& pipe, uint32 pixelRateKHz,
	uint32 width)
{
	pipe = {};
	pipe.active = true;
	pipe.pixelRateKHz = pixelRateKHz;
	pipe.htotal = 2200;
	pipe.pipeWidth = width;
	pipe.pipeHeight = 1080;
	pipe.panelFitterWidth = width;
	pipe.panelFitterHeight = 1080;
	pipe.primaryWidth = width;
	pipe.primaryBytesPerPixel = 4;
}


int
main()
{
	haswell_watermark_configuration configuration = {};
	haswell_watermark_state_result state = {};

	CHECK("reject empty active-pipe configuration",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_INVALID_ARGUMENT);

	set_pipe(configuration.pipes[0], 108000, 1920);
	configuration.memoryLatencyRegisterValues[0] = 75;
	configuration.memoryLatencyRegisterValues[1] = 5;
	configuration.memoryLatencyRegisterValues[2] = 6;
	configuration.memoryLatencyRegisterValues[3] = 7;
	configuration.memoryLatencyRegisterValues[4] = 8;
	configuration.pipes[0].cursorEnabled = true;
	configuration.pipes[0].cursorWidth = 64;
	configuration.pipes[0].cursorBytesPerPixel = 4;
	configuration.pipes[0].fbcEnabled = true;

	CHECK("calculate single-pipe WM_PIPE and LP state",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& state.activePipeCount == 1
			&& state.pipes[0].primaryWM == 53
			&& state.pipes[0].cursorWM != 0
			&& state.lowPowerSelection.enabled[0]
			&& state.fbcEnabled);

	CHECK("preserve unadjusted WM_LINETIME per pipe",
		state.pipes[0].lineTimeEighthUs == 163);

	// A second active pipe must be included in the aggregate LP maximums.
	set_pipe(configuration.pipes[1], 148500, 1920);
	configuration.pipes[1].cursorEnabled = true;
	configuration.pipes[1].cursorWidth = 64;
	configuration.pipes[1].cursorBytesPerPixel = 4;
	CHECK("aggregate all active pipes",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& state.activePipeCount == 2
			&& state.lowPowerPrimary[0] == 26
			&& state.lowPowerCursor[0] >= 1);

	// With one pipe, a wide/high-latency sprite can require the 5:6
	// partition while a narrow primary plane still fits its 128-unit limit.
	configuration = {};
	set_pipe(configuration.pipes[0], 148500, 3840);
	configuration.pipes[0].primaryWidth = 640;
	configuration.pipes[0].spriteEnabled = true;
	configuration.pipes[0].spriteWidth = 3200;
	configuration.pipes[0].spriteBytesPerPixel = 4;
	configuration.memoryLatencyRegisterValues[0] = 10;
	configuration.memoryLatencyRegisterValues[1] = 83;
	configuration.memoryLatencyRegisterValues[2] = 83;
	configuration.memoryLatencyRegisterValues[3] = 83;
	configuration.memoryLatencyRegisterValues[4] = 83;
	configuration.haswellAStep = true;
	CHECK("select 5:6 partition when sprite depth requires it",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& state.partition == HASWELL_WATERMARK_PARTITION_5_6
			&& state.spriteEnabled);

	// FBC is optional. A watermark beyond the 4-bit FBC field must not
	// suppress otherwise valid primary/sprite LP levels.
	configuration = {};
	set_pipe(configuration.pipes[0], 148500, 640);
	configuration.pipes[0].htotal = 700;
	configuration.pipes[0].fbcEnabled = true;
	configuration.memoryLatencyRegisterValues[0] = 10;
	configuration.memoryLatencyRegisterValues[1] = 127;
	configuration.memoryLatencyRegisterValues[2] = 127;
	configuration.memoryLatencyRegisterValues[3] = 127;
	configuration.memoryLatencyRegisterValues[4] = 127;
	configuration.haswellAStep = true;
	CHECK("FBC overflow disables FBC only",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& !state.fbcEnabled
			&& state.lowPowerSelection.enabled[0]);

	// An unselected WM4 can overflow the FBC field without invalidating
	// FBC values for the shallower LP levels that are actually enabled.
	configuration = {};
	set_pipe(configuration.pipes[0], 594000, 256);
	configuration.pipes[0].htotal = 700;
	configuration.pipes[0].fbcEnabled = true;
	configuration.memoryLatencyRegisterValues[0] = 10;
	configuration.memoryLatencyRegisterValues[1] = 5;
	configuration.memoryLatencyRegisterValues[2] = 6;
	configuration.memoryLatencyRegisterValues[3] = 10;
	configuration.memoryLatencyRegisterValues[4] = 127;
	configuration.haswellAStep = true;
	CHECK("ignore FBC overflow at unselected WM4 level",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& state.lowPowerSelection.enabled[2]
			&& state.lowPowerSelection.memoryLevel[2] == 3
			&& state.fbcEnabled);

	// WM4 is optional. If absent, LP2/LP3 use WM2/WM3 rather than
	// rejecting the mode or trying to program a zero-latency WM4.
	configuration = {};
	set_pipe(configuration.pipes[0], 108000, 1920);
	configuration.memoryLatencyRegisterValues[0] = 10;
	configuration.memoryLatencyRegisterValues[1] = 5;
	configuration.memoryLatencyRegisterValues[2] = 6;
	configuration.memoryLatencyRegisterValues[3] = 7;
	configuration.memoryLatencyRegisterValues[4] = 0;
	CHECK("fall back to WM2/WM3 when WM4 latency is absent",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& state.lowPowerSelection.enabled[0]
			&& state.lowPowerSelection.enabled[1]
			&& state.lowPowerSelection.enabled[2]
			&& state.lowPowerSelection.memoryLevel[1] == 2
			&& state.lowPowerSelection.memoryLevel[2] == 3);

	configuration.memoryLatencyRegisterValues[1] = 0;
	CHECK("missing WM1 disables LP chain without invalidating WM_PIPE",
		haswell_calculate_watermark_state(configuration, state)
			== HASWELL_WATERMARK_OK
			&& !state.lowPowerSelection.enabled[0]
			&& !state.lowPowerSelection.enabled[1]
			&& !state.lowPowerSelection.enabled[2]);

	if (sFailures != 0) {
		printf("%ld Haswell watermark state test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell watermark state tests passed\n");
	return 0;
}
