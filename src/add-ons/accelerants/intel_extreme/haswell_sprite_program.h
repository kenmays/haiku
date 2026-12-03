/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Pure Haswell Gen7.5 sprite-plane register image builder.
 */

#ifndef INTEL_HASWELL_SPRITE_PROGRAM_H
#define INTEL_HASWELL_SPRITE_PROGRAM_H

#include "sprite_validation.h"


enum haswell_sprite_yuv_order {
	HASWELL_SPRITE_YUV_ORDER_YUYV = 0,
	HASWELL_SPRITE_YUV_ORDER_UYVY,
	HASWELL_SPRITE_YUV_ORDER_YVYU,
	HASWELL_SPRITE_YUV_ORDER_VYUY
};


struct haswell_sprite_register_write {
	uint32 reg;
	uint32 value;
};


struct haswell_sprite_program {
	uint32 control;
	uint32 stride;
	uint32 position;
	uint32 size;
	uint32 offset;
	uint32 surface;
	uint32 postingReadRegister;
	haswell_sprite_register_write writes[9];
	uint32 writeCount;
};


static inline bool
haswell_get_sprite_registers(pipe_index pipe, uint32& control,
	uint32& stride, uint32& position, uint32& size, uint32& offset,
	uint32& keyValue, uint32& keyMask, uint32& keyMax, uint32& surface)
{
	switch (pipe) {
		case INTEL_PIPE_A:
			control = HASWELL_SPRITE_A_CONTROL;
			stride = HASWELL_SPRITE_A_STRIDE;
			position = HASWELL_SPRITE_A_POSITION;
			size = HASWELL_SPRITE_A_SIZE;
			offset = HASWELL_SPRITE_A_OFFSET;
			keyValue = HASWELL_SPRITE_A_KEYVAL;
			keyMask = HASWELL_SPRITE_A_KEYMSK;
			keyMax = HASWELL_SPRITE_A_KEYMAX;
			surface = HASWELL_SPRITE_A_SURFACE;
			return true;
		case INTEL_PIPE_B:
			control = HASWELL_SPRITE_B_CONTROL;
			stride = HASWELL_SPRITE_B_STRIDE;
			position = HASWELL_SPRITE_B_POSITION;
			size = HASWELL_SPRITE_B_SIZE;
			offset = HASWELL_SPRITE_B_OFFSET;
			keyValue = HASWELL_SPRITE_B_KEYVAL;
			keyMask = HASWELL_SPRITE_B_KEYMSK;
			keyMax = HASWELL_SPRITE_B_KEYMAX;
			surface = HASWELL_SPRITE_B_SURFACE;
			return true;
		case INTEL_PIPE_C:
			control = HASWELL_SPRITE_C_CONTROL;
			stride = HASWELL_SPRITE_C_STRIDE;
			position = HASWELL_SPRITE_C_POSITION;
			size = HASWELL_SPRITE_C_SIZE;
			offset = HASWELL_SPRITE_C_OFFSET;
			keyValue = HASWELL_SPRITE_C_KEYVAL;
			keyMask = HASWELL_SPRITE_C_KEYMSK;
			keyMax = HASWELL_SPRITE_C_KEYMAX;
			surface = HASWELL_SPRITE_C_SURFACE;
			return true;
		default:
			return false;
	}
}


/*
 * Build a linear, unscaled, unrotated sprite update. The caller must already
 * have mapped the source color_space to a hardware format and must validate
 * the source byte order. The surface register is deliberately the final
 * write because it arms the double-buffered update.
 */
static inline haswell_sprite_validation_result
haswell_build_sprite_program(pipe_index pipe,
	const haswell_sprite_descriptor& descriptor,
	haswell_sprite_yuv_order yuvOrder, bool rgbOrderRGBX,
	haswell_sprite_program& program)
{
	program = {};
	haswell_sprite_validation_result validation
		= haswell_validate_sprite_descriptor(descriptor);
	if (validation != HASWELL_SPRITE_VALID)
		return validation;

	uint32 controlRegister;
	uint32 strideRegister;
	uint32 positionRegister;
	uint32 sizeRegister;
	uint32 offsetRegister;
	uint32 keyValueRegister;
	uint32 keyMaskRegister;
	uint32 keyMaxRegister;
	uint32 surfaceRegister;
	if (!haswell_get_sprite_registers(pipe, controlRegister,
			strideRegister, positionRegister, sizeRegister, offsetRegister,
			keyValueRegister, keyMaskRegister, keyMaxRegister, surfaceRegister)) {
		return HASWELL_SPRITE_INVALID_ARGUMENT;
	}

	uint32 control = HASWELL_SPRITE_ENABLE
		| HASWELL_SPRITE_PIPE_GAMMA_ENABLE
		| HASWELL_SPRITE_PIPE_CSC_ENABLE;

	switch (descriptor.format) {
		case HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888:
			control |= HASWELL_SPRITE_FORMAT_RGBX8888;
			if (rgbOrderRGBX)
				control |= HASWELL_SPRITE_RGB_ORDER_RGBX;
			break;
		case HASWELL_SPRITE_PIXEL_FORMAT_YUV422:
			if (yuvOrder > HASWELL_SPRITE_YUV_ORDER_VYUY)
				return HASWELL_SPRITE_INVALID_FORMAT;
			control |= (uint32)yuvOrder << 16;
			break;
		default:
			return HASWELL_SPRITE_INVALID_FORMAT;
	}

	uint64 surfaceOffset = descriptor.allocation_base
		- descriptor.aperture_base;
	if (surfaceOffset > 0xffffffffULL)
		return HASWELL_SPRITE_INVALID_ALLOCATION;

	program.control = control;
	program.stride = descriptor.stride;
	program.position = (descriptor.position_y << 16)
		| descriptor.position_x;
	program.size = ((descriptor.height - 1) << 16)
		| (descriptor.width - 1);
	program.offset = 0;
	program.surface = (uint32)surfaceOffset;
	program.postingReadRegister = surfaceRegister;

	// Source-key comparison is not part of the Haiku overlay contract. Clear
	// all three key registers on every transaction so stale firmware or a
	// previous owner cannot leave keying enabled or retain a prior range.
	// Program every static field before SPR_CTL; SPR_SURF arms the update.
	program.writes[0] = { strideRegister, program.stride };
	program.writes[1] = { positionRegister, program.position };
	program.writes[2] = { keyValueRegister, 0 };
	program.writes[3] = { keyMaskRegister, 0 };
	program.writes[4] = { keyMaxRegister, 0 };
	program.writes[5] = { offsetRegister, program.offset };
	program.writes[6] = { sizeRegister, program.size };
	program.writes[7] = { controlRegister, program.control };
	program.writes[8] = { surfaceRegister, program.surface };
	program.writeCount = 9;
	return HASWELL_SPRITE_VALID;
}



/*
 * Confirm that the first-stage programming has reached the active sprite
 * plane. SPR_CTL and SPR_SURF reads alone are insufficient: Intel defines
 * these plane registers as double-buffered, so SPR_SURFLIVE must also report
 * the requested surface after the update point.
 */
static inline bool
haswell_sprite_program_is_latched(const haswell_sprite_program& program,
	uint32 stagedControl, uint32 stagedSurface, uint32 liveSurface)
{
	return program.writeCount == 9
		&& stagedControl == program.control
		&& (stagedControl & HASWELL_SPRITE_ENABLE) != 0
		&& stagedSurface == program.surface
		&& liveSurface == program.surface;
}


static inline bool
haswell_sprite_live_surface_matches_owner(uint32 liveSurface,
	uint32 ownedSurface)
{
	// Zero means the sprite is not currently fetching a surface. A nonzero
	// live address must match this lifecycle's allocation exactly.
	return liveSurface == 0 || liveSurface == ownedSurface;
}


static inline bool
haswell_build_sprite_disable_program(pipe_index pipe,
	haswell_sprite_program& program)
{
	program = {};
	uint32 controlRegister;
	uint32 strideRegister;
	uint32 positionRegister;
	uint32 sizeRegister;
	uint32 offsetRegister;
	uint32 keyValueRegister;
	uint32 keyMaskRegister;
	uint32 keyMaxRegister;
	uint32 surfaceRegister;
	if (!haswell_get_sprite_registers(pipe, controlRegister,
			strideRegister, positionRegister, sizeRegister, offsetRegister,
			keyValueRegister, keyMaskRegister, keyMaxRegister, surfaceRegister)) {
		return false;
	}

	program.postingReadRegister = surfaceRegister;
	program.writes[0] = { keyValueRegister, 0 };
	program.writes[1] = { keyMaskRegister, 0 };
	program.writes[2] = { keyMaxRegister, 0 };
	program.writes[3] = { controlRegister, 0 };
	program.writes[4] = { surfaceRegister, 0 };
	program.writeCount = 5;
	return true;
}

#endif // INTEL_HASWELL_SPRITE_PROGRAM_H
