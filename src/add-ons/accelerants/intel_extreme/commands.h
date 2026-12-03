/*
 * Copyright 2006-2008, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef COMMANDS_H
#define COMMANDS_H


#include "accelerant.h"


struct command {
	uint32	opcode;

	uint32* Data() { return &opcode; }
};

class QueueCommands {
	public:
		QueueCommands(ring_buffer &ring);
		~QueueCommands();

		void Put(struct command &command, size_t size);
		void PutFlush();
		void PutWaitFor(uint32 event);
		void PutOverlayFlip(uint32 code, bool updateCoefficients);
		void SetHaswellFenceSequence(uint64 sequence)
			{ fFenceSequence = sequence; }
		bool HaswellFencePublished() const { return fFencePublished; }

		void MakeSpace(uint32 size);
		void Write(uint32 data);
		bool IsValid() const { return fLockAcquired && !fFailed; }

	private:
		ring_buffer	&fRingBuffer;
		uint32			fOriginalPosition;
		uint32			fOriginalSpaceLeft;
		bool			fFailed;
		bool			fLockAcquired;
		uint64			fFenceSequence;
		bool			fFencePublished;
};


// commands

struct xy_command : command {
	uint16	dest_bytes_per_row;
	uint8	raster_operation;
	uint8	mode;
	uint16	dest_left;
	uint16	dest_top;
	uint16	dest_right;
	uint16	dest_bottom;
	uint32	dest_base;

	xy_command(uint32 command, uint16 rop)
	{
		opcode = command;
		switch (gInfo->shared_info->bits_per_pixel) {
			case 8:
				mode = COMMAND_MODE_CMAP8;
				break;
			case 15:
				mode = COMMAND_MODE_RGB15;
				break;
			case 16:
				mode = COMMAND_MODE_RGB16;
				break;
			case 32:
				mode = COMMAND_MODE_RGB32;
				opcode |= COMMAND_BLIT_RGBA;
				break;
			default:
				debugger("invalid bits_per_pixel for xy_command");
				mode = 0;
				break;
		}

		dest_bytes_per_row = gInfo->shared_info->bytes_per_row;
		dest_base = gInfo->shared_info->frame_buffer_offset;
		raster_operation = rop;
	}
};

struct xy_source_blit_command : xy_command {
	uint16	source_left;
	uint16	source_top;
	uint16	source_bytes_per_row;
	uint16	reserved;
	uint32	source_base;

	xy_source_blit_command()
		: xy_command(XY_COMMAND_SOURCE_BLIT, 0xcc)
	{
		source_bytes_per_row = dest_bytes_per_row;
		source_base = dest_base;
		reserved = 0;
	}
};

struct xy_color_blit_command : xy_command {
	uint32	color;

	xy_color_blit_command(bool invert)
		: xy_command(XY_COMMAND_COLOR_BLIT, invert ? 0x55 : 0xf0)
	{
	}
};


// Haswell BCS completion fence. Publish the low and high sequence DWords
// with ordered MI_FLUSH_DW writes. DW1 carries GraphicsAddress[31:3] and
// the GGTT destination-address selector in bit 2 (MI_FLUSH_DW_USE_GTT).
struct mi_flush_dw_dword_command : command {
	uint32	address;
	uint32	data;

	mi_flush_dw_dword_command(uint32 destination, uint32 value)
	{
		// Haswell PRM Vol. 2b, MI_FLUSH_DW (BlitterCS), pp. 266-269:
		// Post-Sync Operation = Write Immediate Data; DWord Length = 1.
		// QueueCommands appends a NOOP to preserve 8-byte ring alignment.
		opcode = 0x13004001;
		address = (destination & 0xfffffff8) | (1 << 2);
		data = value;
	}
};

static_assert(sizeof(mi_flush_dw_dword_command) == 3 * sizeof(uint32),
	"Haswell MI_FLUSH_DW DWord fence must be exactly three DWords");

struct xy_setup_mono_pattern_command : xy_command {
	uint32	background_color;
	uint32	foreground_color;
	uint64	pattern;

	xy_setup_mono_pattern_command()
		: xy_command(XY_COMMAND_SETUP_MONO_PATTERN, 0xf0)
	{
		mode |= COMMAND_MODE_SOLID_PATTERN;

		// this defines the clipping window (but clipping is disabled)
		dest_left = 0;
		dest_top = 0;
		dest_right = 0;
		dest_bottom = 0;
	}
};

struct xy_scanline_blit_command : command {
	uint16	dest_left;
	uint16	dest_top;
	uint16	dest_right;
	uint16	dest_bottom;

	xy_scanline_blit_command()
	{
		opcode = XY_COMMAND_SCANLINE_BLIT;
	}
};

#endif	// COMMANDS_H
