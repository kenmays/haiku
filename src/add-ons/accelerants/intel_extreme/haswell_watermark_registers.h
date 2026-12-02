/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Haswell Gen7.5 watermark register map and checked value encoders.
 */

#ifndef INTEL_HASWELL_WATERMARK_REGISTERS_H
#define INTEL_HASWELL_WATERMARK_REGISTERS_H

#include "haswell_watermark_state.h"


enum {
	HASWELL_WM_PIPE_A = 0x45100,
	HASWELL_WM_PIPE_B = 0x45104,
	HASWELL_WM_PIPE_C = 0x45200,

	HASWELL_WM_LP1 = 0x45108,
	HASWELL_WM_LP2 = 0x4510c,
	HASWELL_WM_LP3 = 0x45110,

	HASWELL_WM_LP1_SPR = 0x45120,
	HASWELL_WM_LP2_SPR = 0x45124,
	HASWELL_WM_LP3_SPR = 0x45128,

	HASWELL_WM_MISC = 0x45260,
	HASWELL_ARB_CTL = 0x45000,
	HASWELL_WM_LINETIME_A = 0x45270,
	HASWELL_WM_LINETIME_B = 0x45274,
	HASWELL_WM_LINETIME_C = 0x45278
};


enum {
	HASWELL_WM_PIPE_PRIMARY_SHIFT = 16,
	HASWELL_WM_PIPE_SPRITE_SHIFT = 8,
	HASWELL_WM_PIPE_CURSOR_SHIFT = 0,
	HASWELL_WM_LP_ENABLE = 1U << 31,
	HASWELL_WM_LP_LATENCY_SHIFT = 24,
	HASWELL_WM_LP_FBC_SHIFT = 20,
	HASWELL_WM_LP_PRIMARY_SHIFT = 8,
	HASWELL_WM_MISC_PARTITION_5_6 = 1U,
	HASWELL_WM_MISC_PARTITION_MASK = 1U,
	HASWELL_ARB_CTL_FBC_WATERMARK_DISABLE = 1U << 15
};


struct haswell_watermark_register_image {
	uint32 activePipeMask;
	uint32 pipe[HASWELL_WATERMARK_MAX_PIPES];
	uint32 lowPower[3];
	uint32 lowPowerSprite[3];
	uint32 lineTime[HASWELL_WATERMARK_MAX_PIPES];
	uint32 wmMisc;
	uint32 arbCtl;
};


/*
 * WM_PIPE: primary[23:16], sprite[15:8], cursor[5:0].
 * Reserved bits are written as zero. The documented limits are narrower
 * than the storage fields and are enforced here.
 */
static inline bool
haswell_pack_pipe_watermark(const haswell_watermark_pipe_result& pipe,
	uint32& value)
{
	if (pipe.primaryWM > 127 || pipe.spriteWM > 127
		|| pipe.cursorWM > 63) {
		return false;
	}

	value = (pipe.primaryWM << HASWELL_WM_PIPE_PRIMARY_SHIFT)
		| (pipe.spriteWM << HASWELL_WM_PIPE_SPRITE_SHIFT)
		| pipe.cursorWM;
	return true;
}


/*
 * WM_LP: enable[31], latency[30:24], FBC[23:20], primary[18:8],
 * cursor[7:0]. Bit 19 is reserved and is written as zero.
 */
static inline bool
haswell_pack_low_power_watermark(bool enabled, uint32 latencyField,
	uint32 fbc, uint32 primary, uint32 cursor, uint32& value)
{
	if (!enabled) {
		value = 0;
		return true;
	}
	if (latencyField == 0 || latencyField > 0x7f || fbc > 0xf
		|| primary > 0x7ff || cursor > 0xff) {
		return false;
	}

	value = HASWELL_WM_LP_ENABLE
		| (latencyField << HASWELL_WM_LP_LATENCY_SHIFT)
		| (fbc << HASWELL_WM_LP_FBC_SHIFT)
		| (primary << HASWELL_WM_LP_PRIMARY_SHIFT)
		| cursor;
	return true;
}


/* Haswell WM_LP*_SPR carries the sprite watermark in bits [9:0]. */
static inline bool
haswell_pack_low_power_sprite_watermark(bool enabled, uint32 sprite,
	uint32& value)
{
	if (!enabled) {
		value = 0;
		return true;
	}
	if (sprite > 0x3ff)
		return false;

	value = sprite;
	return true;
}


/*
 * Preserve unrelated WM_MISC fields. Bit 0 selects 5:6 when set and 1:2
 * when clear. The caller remains responsible for applying this value only
 * inside the documented watermark/display transaction.
 */
static inline bool
haswell_update_watermark_misc(uint32 current, uint32 partition,
	uint32& value)
{
	if (partition > HASWELL_WATERMARK_PARTITION_5_6)
		return false;

	if (partition == HASWELL_WATERMARK_PARTITION_5_6)
		value = current | HASWELL_WM_MISC_PARTITION_MASK;
	else
		value = current & ~HASWELL_WM_MISC_PARTITION_MASK;
	return true;
}



/*
 * ARB_CTL bit 15 disables the FBC watermark. Preserve all other arbitration
 * controls while selecting the state calculated for the LP registers.
 */
static inline uint32
haswell_update_arb_ctl_fbc(uint32 current, bool fbcWatermarkEnabled)
{
	if (fbcWatermarkEnabled)
		return current & ~HASWELL_ARB_CTL_FBC_WATERMARK_DISABLE;
	return current | HASWELL_ARB_CTL_FBC_WATERMARK_DISABLE;
}

/*
 * Replace only WM_LINETIME[8:0], preserving IPS line time and all other
 * register fields. The line-time calculation itself is done separately.
 */
static inline bool
haswell_update_watermark_line_time(uint32 current, uint32 lineTime,
	uint32& value)
{
	if (lineTime == 0 || lineTime > 0x1ff)
		return false;

	value = (current & ~0x1ffU) | lineTime;
	return true;
}


/*
 * Build the complete register image from a validated calculation result.
 * This function does not read or write MMIO. Existing WM_MISC and line-time
 * values are supplied so unrelated fields can be preserved.
 */
static inline bool
haswell_build_watermark_register_image(
	const haswell_watermark_state_result& state, uint32 currentWMMisc,
	uint32 currentArbCtl,
	const uint32 currentLineTime[HASWELL_WATERMARK_MAX_PIPES],
	haswell_watermark_register_image& image)
{
	if (state.activePipeCount == 0
		|| state.activePipeCount > HASWELL_WATERMARK_MAX_PIPES
		|| currentLineTime == NULL
		|| (state.lowPowerSelection.enabled[1]
			&& !state.lowPowerSelection.enabled[0])
		|| (state.lowPowerSelection.enabled[2]
			&& !state.lowPowerSelection.enabled[1])
		|| (state.fbcEnabled
			&& !state.lowPowerSelection.enabled[0])) {
		return false;
	}

	uint32 activePipeCount = 0;
	for (uint32 pipe = 0; pipe < HASWELL_WATERMARK_MAX_PIPES; pipe++) {
		if (state.pipes[pipe].lineTimeEighthUs != 0)
			activePipeCount++;
	}
	if (activePipeCount != state.activePipeCount)
		return false;

	image = {};
	for (uint32 pipe = 0; pipe < HASWELL_WATERMARK_MAX_PIPES; pipe++) {
		if (state.pipes[pipe].lineTimeEighthUs != 0) {
			image.activePipeMask |= 1U << pipe;
			if (!haswell_pack_pipe_watermark(state.pipes[pipe],
					image.pipe[pipe])
				|| !haswell_update_watermark_line_time(
					currentLineTime[pipe],
					state.pipes[pipe].lineTimeEighthUs,
					image.lineTime[pipe])) {
				return false;
			}
		}
	}

	for (uint32 level = 0; level < 3; level++) {
		if (!haswell_pack_low_power_watermark(
				state.lowPowerSelection.enabled[level],
				state.lowPowerSelection.latencyField[level],
				state.fbcEnabled ? state.lowPowerFBC[level] : 0,
				state.lowPowerPrimary[level],
				state.lowPowerCursor[level],
				image.lowPower[level])
			|| !haswell_pack_low_power_sprite_watermark(
				state.lowPowerSelection.enabled[level],
				state.lowPowerSprite[level],
				image.lowPowerSprite[level])) {
			return false;
		}
	}

	if (!haswell_update_watermark_misc(currentWMMisc, state.partition,
			image.wmMisc)) {
		return false;
	}
	image.arbCtl = haswell_update_arb_ctl_fbc(currentArbCtl,
		state.fbcEnabled);
	return true;
}


#define HASWELL_WATERMARK_MAX_REGISTER_WRITES 20


struct haswell_watermark_register_write {
	uint32 offset;
	uint32 value;
};


struct haswell_watermark_write_plan {
	uint32 count;
	haswell_watermark_register_write writes[
		HASWELL_WATERMARK_MAX_REGISTER_WRITES];
};


static inline bool
haswell_append_watermark_write(haswell_watermark_write_plan& plan,
	uint32 offset, uint32 value)
{
	if (plan.count >= HASWELL_WATERMARK_MAX_REGISTER_WRITES)
		return false;

	plan.writes[plan.count].offset = offset;
	plan.writes[plan.count].value = value;
	plan.count++;
	return true;
}


/*
 * Build an ordered register-write plan. This is still a pure operation:
 * callers must hold the display lock, validate power-well availability, and
 * execute the writes through the platform's MMIO accessor.
 *
 * The sequence first disables LP3 -> LP2 -> LP1, changes the partition and
 * per-pipe watermarks, writes all LP payloads with enable clear, updates the
 * FBC watermark-disable bit, then enables LP1 -> LP2 -> LP3. This preserves
 * the PRM's bottom-up LP enable dependency and avoids exposing partially
 * updated LP payloads as enabled state.
 */
static inline bool
haswell_build_watermark_write_plan(
	const haswell_watermark_register_image& image,
	haswell_watermark_write_plan& plan)
{
	static const uint32 kPipeRegisters[HASWELL_WATERMARK_MAX_PIPES] = {
		HASWELL_WM_PIPE_A, HASWELL_WM_PIPE_B, HASWELL_WM_PIPE_C
	};
	static const uint32 kLineTimeRegisters[HASWELL_WATERMARK_MAX_PIPES] = {
		HASWELL_WM_LINETIME_A, HASWELL_WM_LINETIME_B,
		HASWELL_WM_LINETIME_C
	};
	static const uint32 kLowPowerRegisters[3] = {
		HASWELL_WM_LP1, HASWELL_WM_LP2, HASWELL_WM_LP3
	};
	static const uint32 kLowPowerSpriteRegisters[3] = {
		HASWELL_WM_LP1_SPR, HASWELL_WM_LP2_SPR,
		HASWELL_WM_LP3_SPR
	};

	if ((image.activePipeMask
			& ~((1U << HASWELL_WATERMARK_MAX_PIPES) - 1)) != 0) {
		return false;
	}
	for (uint32 pipe = 0; pipe < HASWELL_WATERMARK_MAX_PIPES; pipe++) {
		if ((image.activePipeMask & (1U << pipe)) == 0)
			continue;
		uint32 pipeValue = image.pipe[pipe];
		if ((image.lineTime[pipe] & 0x1ff) == 0
			|| (pipeValue & 0xff0000c0U) != 0
			|| ((pipeValue >> 16) & 0xff) == 0
			|| ((pipeValue >> 16) & 0xff) > 127
			|| ((pipeValue >> 8) & 0xff) > 127
			|| (pipeValue & 0x3f) > 63) {
			return false;
		}
	}

	bool previousLevelEnabled = true;
	for (uint32 level = 0; level < 3; level++) {
		uint32 lowPower = image.lowPower[level];
		bool enabled = (lowPower & HASWELL_WM_LP_ENABLE) != 0;
		if ((enabled && (!previousLevelEnabled
				|| ((lowPower >> HASWELL_WM_LP_LATENCY_SHIFT) & 0x7f) == 0
				|| (lowPower & (1U << 19)) != 0))
			|| (!enabled && (lowPower != 0
				|| image.lowPowerSprite[level] != 0))
			|| image.lowPowerSprite[level] > 0x3ff) {
			return false;
		}
		previousLevelEnabled = enabled;
	}

	plan = {};

	// Disable from the deepest LP state toward LP1.
	for (int32 level = 2; level >= 0; level--) {
		if (!haswell_append_watermark_write(plan,
				kLowPowerRegisters[level], 0)) {
			return false;
		}
	}

	if (!haswell_append_watermark_write(plan, HASWELL_WM_MISC,
			image.wmMisc)) {
		return false;
	}

	for (uint32 pipe = 0; pipe < HASWELL_WATERMARK_MAX_PIPES; pipe++) {
		if ((image.activePipeMask & (1U << pipe)) == 0)
			continue;
		if (!haswell_append_watermark_write(plan, kPipeRegisters[pipe],
				image.pipe[pipe])
			|| !haswell_append_watermark_write(plan,
				kLineTimeRegisters[pipe], image.lineTime[pipe])) {
			return false;
		}
	}

	for (uint32 level = 0; level < 3; level++) {
		if (!haswell_append_watermark_write(plan,
				kLowPowerSpriteRegisters[level],
				image.lowPowerSprite[level])) {
			return false;
		}
	}

	// Program the payload with enable clear. Enable bits are asserted only
	// in the final bottom-up pass.
	for (uint32 level = 0; level < 3; level++) {
		if (!haswell_append_watermark_write(plan,
				kLowPowerRegisters[level],
				image.lowPower[level] & ~HASWELL_WM_LP_ENABLE)) {
			return false;
		}
	}

	if (!haswell_append_watermark_write(plan, HASWELL_ARB_CTL,
			image.arbCtl)) {
		return false;
	}

	for (uint32 level = 0; level < 3; level++) {
		if ((image.lowPower[level] & HASWELL_WM_LP_ENABLE) == 0)
			continue;
		if (!haswell_append_watermark_write(plan,
				kLowPowerRegisters[level], image.lowPower[level])) {
			return false;
		}
	}

	return true;
}

#endif // INTEL_HASWELL_WATERMARK_REGISTERS_H
