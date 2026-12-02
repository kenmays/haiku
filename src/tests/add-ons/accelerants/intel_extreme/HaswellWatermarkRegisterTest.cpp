/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_watermark_registers.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


int
main()
{
	uint32 value = 0;

	haswell_watermark_pipe_result pipe = {};
	pipe.primaryWM = 127;
	pipe.spriteWM = 64;
	pipe.cursorWM = 63;
	CHECK("pack WM_PIPE fields",
		haswell_pack_pipe_watermark(pipe, value)
			&& value == ((127U << 16) | (64U << 8) | 63U));
	pipe.primaryWM = 128;
	CHECK("reject WM_PIPE primary overflow",
		!haswell_pack_pipe_watermark(pipe, value));

	CHECK("pack enabled WM_LP fields",
		haswell_pack_low_power_watermark(true, 16, 15, 768, 255, value)
			&& value == (0x80000000U | (16U << 24) | (15U << 20)
				| (768U << 8) | 255U));
	CHECK("pack disabled WM_LP with zero fields",
		haswell_pack_low_power_watermark(false, 0, 0, 0, 0, value)
			&& value == 0);
	CHECK("reject WM_LP latency overflow",
		!haswell_pack_low_power_watermark(true, 128, 0, 0, 0, value));
	CHECK("reject WM_LP FBC overflow",
		!haswell_pack_low_power_watermark(true, 1, 16, 0, 0, value));
	CHECK("reject WM_LP primary overflow",
		!haswell_pack_low_power_watermark(true, 1, 0, 2048, 0, value));
	CHECK("reject WM_LP cursor overflow",
		!haswell_pack_low_power_watermark(true, 1, 0, 0, 256, value));

	CHECK("pack sprite LP value",
		haswell_pack_low_power_sprite_watermark(true, 640, value)
			&& value == 640);
	CHECK("reject sprite LP field overflow",
		!haswell_pack_low_power_sprite_watermark(true, 1024, value));
	CHECK("clear disabled sprite LP register",
		haswell_pack_low_power_sprite_watermark(false, 640, value)
			&& value == 0);

	uint32 updated = 0;
	CHECK("preserve unrelated WM_MISC bits for 5:6",
		haswell_update_watermark_misc(0xa5a50000, 
			HASWELL_WATERMARK_PARTITION_5_6, updated)
			&& updated == 0xa5a50001);
	CHECK("preserve unrelated WM_MISC bits for 1:2",
		haswell_update_watermark_misc(0xa5a50001,
			HASWELL_WATERMARK_PARTITION_1_2, updated)
			&& updated == 0xa5a50000);
	CHECK("reject invalid WM_MISC partition",
		!haswell_update_watermark_misc(0, 2, updated));

	CHECK("disable FBC watermark while preserving ARB_CTL bits",
		haswell_update_arb_ctl_fbc(0x1234, false) == 0x9234);
	CHECK("enable FBC watermark while preserving ARB_CTL bits",
		haswell_update_arb_ctl_fbc(0x9234, true) == 0x1234);

	CHECK("update WM_LINETIME while preserving IPS field",
		haswell_update_watermark_line_time(0x01ff1234, 119, updated)
			&& updated == ((0x01ff1234U & ~0x1ffU) | 119));
	CHECK("reject zero line time",
		!haswell_update_watermark_line_time(0, 0, updated));
	CHECK("reject line time overflow",
		!haswell_update_watermark_line_time(0, 512, updated));

	haswell_watermark_state_result state = {};
	state.activePipeCount = 1;
	state.partition = HASWELL_WATERMARK_PARTITION_1_2;
	state.pipes[0].lineTimeEighthUs = 119;
	state.pipes[0].primaryWM = 53;
	state.pipes[0].spriteWM = 42;
	state.pipes[0].cursorWM = 6;
	state.lowPowerSelection.enabled[0] = true;
	state.lowPowerSelection.latencyField[0] = 10;
	state.lowPowerPrimary[0] = 19;
	state.lowPowerSprite[0] = 19;
	state.lowPowerCursor[0] = 6;
	state.lowPowerFBC[0] = 3;
	state.fbcEnabled = true;
	uint32 currentLineTime[3] = { 0x00100000, 0, 0 };
	haswell_watermark_register_image image = {};
	CHECK("build complete register image",
		haswell_build_watermark_register_image(state, 0x12345678,
			0x1234, currentLineTime, image)
			&& image.pipe[0] == ((53U << 16) | (42U << 8) | 6U)
			&& image.lowPower[0] == (0x80000000U | (10U << 24)
				| (3U << 20) | (19U << 8) | 6U)
			&& image.lowPowerSprite[0] == 19
			&& image.lineTime[0] == 0x00100077
			&& image.wmMisc == 0x12345678
			&& image.arbCtl == 0x1234
			&& image.activePipeMask == 1);

	haswell_watermark_write_plan plan = {};
	CHECK("build ordered watermark write plan",
		haswell_build_watermark_write_plan(image, plan)
			&& plan.count == 14
			&& plan.writes[0].offset == HASWELL_WM_LP3
			&& plan.writes[1].offset == HASWELL_WM_LP2
			&& plan.writes[2].offset == HASWELL_WM_LP1
			&& plan.writes[3].offset == HASWELL_WM_MISC
			&& plan.writes[4].offset == HASWELL_WM_PIPE_A
			&& plan.writes[5].offset == HASWELL_WM_LINETIME_A
			&& plan.writes[6].offset == HASWELL_WM_LP1_SPR
			&& plan.writes[9].offset == HASWELL_WM_LP1
			&& (plan.writes[9].value & HASWELL_WM_LP_ENABLE) == 0
			&& plan.writes[12].offset == HASWELL_ARB_CTL
			&& plan.writes[13].offset == HASWELL_WM_LP1
			&& (plan.writes[13].value & HASWELL_WM_LP_ENABLE) != 0);

	haswell_watermark_register_image fullImage = image;
	fullImage.activePipeMask = 7;
	fullImage.lineTime[1] = 119;
	fullImage.lineTime[2] = 119;
	fullImage.pipe[1] = 2U << 16;
	fullImage.pipe[2] = 2U << 16;
	fullImage.lowPower[1] = HASWELL_WM_LP_ENABLE | (11U << 24)
		| (20U << 8);
	fullImage.lowPower[2] = HASWELL_WM_LP_ENABLE | (12U << 24)
		| (21U << 8);
	haswell_watermark_write_plan fullPlan = {};
	CHECK("maximum three-pipe transaction fits write-plan capacity",
		haswell_build_watermark_write_plan(fullImage, fullPlan)
			&& fullPlan.count == HASWELL_WATERMARK_MAX_REGISTER_WRITES
			&& fullPlan.writes[19].offset == HASWELL_WM_LP3);
	fullImage.activePipeMask = 8;
	CHECK("reject out-of-range pipe mask",
		!haswell_build_watermark_write_plan(fullImage, fullPlan));

	state.lowPowerSelection.enabled[0] = false;
	state.lowPowerSelection.enabled[1] = true;
	CHECK("reject non-bottom-up LP enable image",
		!haswell_build_watermark_register_image(state, 0x12345678,
			0x1234, currentLineTime, image));

	if (sFailures != 0) {
		printf("%ld Haswell watermark register test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell watermark register tests passed\n");
	return 0;
}
