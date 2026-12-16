/*
 * Copyright 2006-2008, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef INTEL_EXTREME_ACCELERANT_H
#define INTEL_EXTREME_ACCELERANT_H


#include "intel_extreme.h"

#include <Debug.h>

#include <edid.h>
#include <video_overlay.h>

#include "Ports.h"
#include "Pipes.h"


#define HASWELL_SPRITE_OVERLAY_MAGIC 0x48535753

struct overlay {
	overlay_buffer	buffer;
	addr_t			buffer_base;
	uint32			buffer_offset;
	addr_t			state_base;
	uint32			state_offset;
	uint32			allocation_size;
	uint32			haswell_magic;
};

struct overlay_frame {
	int16			h_start;
	int16			v_start;
	uint16			width;
	uint16			height;
};

struct accelerant_info {
	uint8*			registers;
	area_id			regs_area;

	intel_shared_info* shared_info;
	area_id			shared_info_area;

	display_mode*	mode_list;		// cloned list of standard display modes
	area_id			mode_list_area;

	struct overlay_registers* overlay_registers;
	overlay*		current_overlay;
	overlay_view	last_overlay_view;
	overlay_frame	last_overlay_frame;
	uint32			last_horizontal_overlay_scale;
	uint32			last_vertical_overlay_scale;
	uint32			overlay_position_buffer_offset;

	uint32			port_count;
	Port*			ports[MAX_PORTS];

	uint32			pipe_count;
	Pipe*			pipes[MAX_PIPES];

	edid1_info		edid_info;
	bool			has_edid;

	// limited 3D support for overlay on i965
	addr_t			context_base;
	uint32			context_offset;
	bool			context_set;

	int				device;
	uint8			head_mode;
	bool			is_clone;
};


#define HEAD_MODE_A_ANALOG		0x0001
#define HEAD_MODE_B_DIGITAL		0x0002
#define HEAD_MODE_LVDS_PANEL	0x0008

extern accelerant_info* gInfo;

// register access

inline uint32
read32(uint32 encodedRegister)
{
	return *(volatile uint32*)(gInfo->registers
		+ gInfo->shared_info->register_blocks[REGISTER_BLOCK(encodedRegister)]
		+ REGISTER_REGISTER(encodedRegister));
}

inline void
write32(uint32 encodedRegister, uint32 value)
{
	*(volatile uint32*)(gInfo->registers
		+ gInfo->shared_info->register_blocks[REGISTER_BLOCK(encodedRegister)]
		+ REGISTER_REGISTER(encodedRegister)) = value;
}

void dump_registers(void);

// dpms.cpp
extern void enable_display_plane(bool enable);
extern void set_display_power_mode(uint32 mode);

// engine.cpp
extern void uninit_ring_buffer(ring_buffer &ringBuffer);
extern void setup_ring_buffer(ring_buffer &ringBuffer, const char* name);
extern void intel_wait_engine_idle(void);

// modes.cpp
extern status_t wait_for_vblank(void);
extern status_t wait_for_pipe_vblank(pipe_index pipe);
extern status_t intel_haswell_sprite_retire(void);
extern status_t intel_haswell_sprite_retire_pipe(haswell_overlay_token token,
	pipe_index pipe);
extern status_t intel_haswell_sprite_hide(void);
extern status_t intel_haswell_sprite_configure(const overlay_buffer* buffer,
	const overlay_window* window, const overlay_view* view);
extern status_t intel_haswell_acquire_display_power_well(void);
extern status_t intel_haswell_release_display_power_well(void);
extern status_t intel_haswell_cursor_retire(void);
extern status_t intel_haswell_cursor_restore(void);
extern void set_frame_buffer_base(void);
extern status_t create_mode_list(void);

// memory.cpp
extern void intel_free_memory(addr_t base);
extern status_t intel_free_memory_checked(addr_t base);
extern status_t intel_pin_display_allocation(addr_t base);
extern status_t intel_unpin_display_allocation(addr_t base);
extern status_t intel_allocate_memory(size_t size, uint32 flags, addr_t &base,
	uint32 alignment = 0);

#endif	/* INTEL_EXTREME_ACCELERANT_H */
