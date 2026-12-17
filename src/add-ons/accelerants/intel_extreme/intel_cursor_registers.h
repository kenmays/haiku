/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Intel display cursor register layouts. This header only describes
 * register placement and capabilities; it does not authorize programming a
 * platform until its cursor format, address and retirement rules are wired
 * into the accelerant.
 */

#ifndef INTEL_CURSOR_REGISTERS_H
#define INTEL_CURSOR_REGISTERS_H

#include <stdint.h>


enum intel_cursor_layout {
	INTEL_CURSOR_LAYOUT_I845_865,
	INTEL_CURSOR_LAYOUT_I9XX,
	INTEL_CURSOR_LAYOUT_G4X,
	INTEL_CURSOR_LAYOUT_VLV,
	INTEL_CURSOR_LAYOUT_IVB,
	INTEL_CURSOR_LAYOUT_CHV,
	INTEL_CURSOR_LAYOUT_TGL
};


enum intel_cursor_pipe_id {
	INTEL_CURSOR_PIPE_ID_A,
	INTEL_CURSOR_PIPE_ID_B,
	INTEL_CURSOR_PIPE_ID_C,
	INTEL_CURSOR_PIPE_ID_D
};


struct intel_cursor_register_set {
	uint32_t control;
	uint32_t base;
	uint32_t position;
	uint32_t sizeOrFbc;
	uint32_t live;
	bool hasSize;
	bool hasFbcControl;
	bool hasLiveSurface;
	bool requiresPhysicalAddress;
};


static inline bool
intel_cursor_register_set_for_layout(enum intel_cursor_layout layout,
	enum intel_cursor_pipe_id pipe, intel_cursor_register_set& registers)
{
	uint32_t offset;
	bool hasSize = false;
	bool hasFbcControl = false;
	bool hasLiveSurface = false;
	bool requiresPhysicalAddress = false;

	switch (layout) {
		case INTEL_CURSOR_LAYOUT_I845_865:
			if (pipe != INTEL_CURSOR_PIPE_ID_A)
				return false;
			offset = 0x70080;
			hasSize = true;
			requiresPhysicalAddress = true;
			break;

		case INTEL_CURSOR_LAYOUT_I9XX:
		case INTEL_CURSOR_LAYOUT_G4X:
			if (pipe == INTEL_CURSOR_PIPE_ID_A)
				offset = 0x70080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_B)
				offset = 0x700c0;
			else
				return false;
			hasLiveSurface = layout == INTEL_CURSOR_LAYOUT_G4X;
			break;

		case INTEL_CURSOR_LAYOUT_VLV:
			// ValleyView's cursor registers are in the display MMIO block,
			// but unlike Ivy Bridge the B cursor is at 0x700c0 (not 0x71080).
			// The caller adds VLV_DISPLAY_BASE when mapping this register set.
			if (pipe == INTEL_CURSOR_PIPE_ID_A)
				offset = 0x70080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_B)
				offset = 0x700c0;
			else
				return false;
			hasLiveSurface = true;
			break;

		case INTEL_CURSOR_LAYOUT_IVB:
			if (pipe == INTEL_CURSOR_PIPE_ID_A)
				offset = 0x70080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_B)
				offset = 0x71080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_C)
				offset = 0x72080;
			else
				return false;
			hasFbcControl = true;
			hasLiveSurface = true;
			break;

		case INTEL_CURSOR_LAYOUT_CHV:
			if (pipe == INTEL_CURSOR_PIPE_ID_A)
				offset = 0x70080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_B)
				offset = 0x700c0;
			else if (pipe == INTEL_CURSOR_PIPE_ID_C)
				offset = 0x700e0;
			else
				return false;
			hasFbcControl = true;
			hasLiveSurface = true;
			break;

		case INTEL_CURSOR_LAYOUT_TGL:
			if (pipe == INTEL_CURSOR_PIPE_ID_A)
				offset = 0x70080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_B)
				offset = 0x71080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_C)
				offset = 0x72080;
			else if (pipe == INTEL_CURSOR_PIPE_ID_D)
				offset = 0x73080;
			else
				return false;
			hasFbcControl = true;
			hasLiveSurface = true;
			break;

		default:
			return false;
	}

	registers.control = offset;
	registers.base = offset + 4;
	registers.position = offset + 8;
	registers.sizeOrFbc = hasSize ? 0x700a0
		: hasFbcControl ? offset + 0x20 : 0;
	registers.live = hasLiveSurface ? offset + 0x2c : 0;
	registers.hasSize = hasSize;
	registers.hasFbcControl = hasFbcControl;
	registers.hasLiveSurface = hasLiveSurface;
	registers.requiresPhysicalAddress = requiresPhysicalAddress;
	return true;
}

#endif // INTEL_CURSOR_REGISTERS_H
