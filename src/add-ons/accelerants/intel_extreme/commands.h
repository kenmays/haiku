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


// Haswell BCS completion fence. MI_FLUSH_DW Post-Sync Operation 1 writes
// the immediate data as one QWord. A single QWord store is the completion
// commit record; splitting the sequence into two DWord stores would let a
// waiter observe the new low half before the high-half store has completed.
// DW1 carries GraphicsAddress[31:3] and the GGTT selector in bit 2.
struct mi_flush_dw_qword_command : command {
	uint32	address_low;
	uint32	address_high;
	uint32	data_low;
	uint32	data_high;

	mi_flush_dw_qword_command(uint32 destination, uint64 value)
	{
		// Haswell PRM Vol. 2b, MI_FLUSH_DW (BlitterCS):
		// Post-Sync Operation = Write Immediate Data; QWord data.
		// The packet contains DW0, a 64-bit destination, and 64-bit data.
		// GGTT offsets are 32-bit in this driver; upper address is zero.
		// Destination must be QWord-aligned, with address bit 5 clear.
		opcode = 0x13004003;
		address_low = (destination & 0xfffffff8) | (1 << 2);
		address_high = 0;
		data_low = (uint32)value;
		data_high = (uint32)(value >> 32);
	}
};

static_assert(sizeof(mi_flush_dw_qword_command) == 5 * sizeof(uint32),
	"Haswell MI_FLUSH_DW QWord fence must be exactly five DWords");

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
