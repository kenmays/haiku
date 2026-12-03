/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_sprite_program.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


static haswell_sprite_descriptor
make_descriptor(haswell_sprite_pixel_format format)
{
	haswell_sprite_descriptor descriptor = {};
	descriptor.aperture_base = 0x100000;
	descriptor.aperture_size = 0x100000;
	descriptor.allocation_base = 0x101000;
	descriptor.allocation_size = 0x10000;
	descriptor.stride = format == HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888
		? 256 : 128;
	descriptor.width = 64;
	descriptor.height = 32;
	descriptor.position_x = 10;
	descriptor.position_y = 20;
	descriptor.pipe_width = 1920;
	descriptor.pipe_height = 1080;
	descriptor.format = format;
	return descriptor;
}


int
main()
{
	haswell_sprite_program program = {};
	haswell_sprite_descriptor descriptor
		= make_descriptor(HASWELL_SPRITE_PIXEL_FORMAT_RGBX8888);

	CHECK("build Pipe A RGBX8888 program",
		haswell_build_sprite_program(INTEL_PIPE_A, descriptor,
			HASWELL_SPRITE_YUV_ORDER_YUYV, false, program)
			== HASWELL_SPRITE_VALID
			&& (program.control & (HASWELL_SPRITE_SOURCE_KEY
				| HASWELL_SPRITE_DEST_KEY
				| HASWELL_SPRITE_INTERNAL_GAMMA_ENABLE)) == 0
			&& program.control == (HASWELL_SPRITE_ENABLE
				| HASWELL_SPRITE_PIPE_GAMMA_ENABLE
				| HASWELL_SPRITE_PIPE_CSC_ENABLE
				| HASWELL_SPRITE_FORMAT_RGBX8888)
			&& program.stride == 256
			&& program.position == 0x0014000a
			&& program.size == 0x001f003f
			&& program.offset == 0
			&& program.surface == 0x1000
			&& program.writeCount == 9
			&& program.writes[0].reg == HASWELL_SPRITE_A_STRIDE
			&& program.writes[2].reg == HASWELL_SPRITE_A_KEYVAL
			&& program.writes[2].value == 0
			&& program.writes[3].reg == HASWELL_SPRITE_A_KEYMSK
			&& program.writes[3].value == 0
			&& program.writes[4].reg == HASWELL_SPRITE_A_KEYMAX
			&& program.writes[4].value == 0
			&& program.writes[7].reg == HASWELL_SPRITE_A_CONTROL
			&& program.writes[8].reg == HASWELL_SPRITE_A_SURFACE
			&& program.postingReadRegister == HASWELL_SPRITE_A_SURFACE);

	CHECK("RGB byte-order selector is explicit",
		haswell_build_sprite_program(INTEL_PIPE_B, descriptor,
			HASWELL_SPRITE_YUV_ORDER_YUYV, true, program)
			== HASWELL_SPRITE_VALID
			&& (program.control & HASWELL_SPRITE_RGB_ORDER_RGBX) != 0
			&& program.writes[0].reg == HASWELL_SPRITE_B_STRIDE
			&& program.writes[8].reg == HASWELL_SPRITE_B_SURFACE);

	descriptor = make_descriptor(HASWELL_SPRITE_PIXEL_FORMAT_YUV422);
	CHECK("build Pipe C YUV422 UYVY program",
		haswell_build_sprite_program(INTEL_PIPE_C, descriptor,
			HASWELL_SPRITE_YUV_ORDER_UYVY, false, program)
			== HASWELL_SPRITE_VALID
			&& (program.control & HASWELL_SPRITE_FORMAT_MASK) == 0
			&& (program.control & HASWELL_SPRITE_YUV_ORDER_MASK)
				== HASWELL_SPRITE_YUV_ORDER_UYVY << 16
			&& program.writes[8].reg == HASWELL_SPRITE_C_SURFACE);

	CHECK("reject invalid YUV order",
		haswell_build_sprite_program(INTEL_PIPE_A, descriptor,
			(haswell_sprite_yuv_order)4, false, program)
			== HASWELL_SPRITE_INVALID_FORMAT);

	CHECK("reject unsupported pipe",
		haswell_build_sprite_program((pipe_index)0xffffffffU, descriptor,
			HASWELL_SPRITE_YUV_ORDER_YUYV, false, program)
			== HASWELL_SPRITE_INVALID_ARGUMENT);

	CHECK("confirm only a live latched sprite surface",
		haswell_build_sprite_program(INTEL_PIPE_A, descriptor,
			HASWELL_SPRITE_YUV_ORDER_YUYV, false, program)
			== HASWELL_SPRITE_VALID
			&& haswell_sprite_program_is_latched(program,
				program.control, program.surface, program.surface)
			&& !haswell_sprite_program_is_latched(program,
				program.control, program.surface, 0)
			&& !haswell_sprite_program_is_latched(program,
				program.control, program.surface + 0x1000,
				program.surface + 0x1000)
			&& !haswell_sprite_program_is_latched(program,
				program.control & ~HASWELL_SPRITE_ENABLE,
				program.surface, program.surface)
			&& !haswell_sprite_program_is_latched(program,
				program.control ^ (1 << 20),
				program.surface, program.surface));

	CHECK("live surface ownership accepts disabled or exact owner",
		haswell_sprite_live_surface_matches_owner(0, 0x1000)
			&& haswell_sprite_live_surface_matches_owner(0x1000, 0x1000)
			&& !haswell_sprite_live_surface_matches_owner(0x2000, 0x1000));

	CHECK("build ordered disable program",
		haswell_build_sprite_disable_program(INTEL_PIPE_B, program)
			&& program.writeCount == 5
			&& program.writes[0].reg == HASWELL_SPRITE_B_KEYVAL
			&& program.writes[1].reg == HASWELL_SPRITE_B_KEYMSK
			&& program.writes[2].reg == HASWELL_SPRITE_B_KEYMAX
			&& program.writes[3].reg == HASWELL_SPRITE_B_CONTROL
			&& program.writes[3].value == 0
			&& program.writes[4].reg == HASWELL_SPRITE_B_SURFACE
			&& program.writes[4].value == 0
			&& program.postingReadRegister == HASWELL_SPRITE_B_SURFACE);

	if (sFailures != 0) {
		printf("%ld Haswell sprite program test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell sprite program tests passed\n");
	return 0;
}
