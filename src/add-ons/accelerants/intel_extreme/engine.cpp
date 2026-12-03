/*
 * Copyright 2006-2007, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include <Debug.h>

#include "accelerant.h"
#include "accelerant_protos.h"
#include "commands.h"


#undef TRACE
//#define TRACE_ENGINE
#ifdef TRACE_ENGINE
#	define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#	define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


static engine_token sEngineToken = {1, 0 /*B_2D_ACCELERATION*/, NULL};


QueueCommands::QueueCommands(ring_buffer &ring)
	:
	fRingBuffer(ring),
	fOriginalPosition(0),
	fOriginalSpaceLeft(0),
	fFailed(false)
{
	acquire_lock(&fRingBuffer.lock);
	fOriginalPosition = fRingBuffer.position;
	fOriginalSpaceLeft = fRingBuffer.space_left;
}


QueueCommands::~QueueCommands()
{
	if (!fFailed) {
		if (fRingBuffer.position & 0x07) {
			// make sure the command is properly aligned
			Write(COMMAND_NOOP);
		}

		// We must make sure memory is written back in case the ring buffer
		// is in write combining mode - releasing the lock does this, as the
		// buffer is flushed on a locked memory operation (which is what this
		// benaphore does), but it must happen before writing the new tail...
		int32 flush;
		atomic_add(&flush, 1);

		write32(fRingBuffer.register_base + RING_BUFFER_TAIL,
			fRingBuffer.position);
	} else {
		// No tail was published, so none of this batch is visible to the GPU.
		// Restore the software-side ring accounting for the next queue owner.
		fRingBuffer.position = fOriginalPosition;
		fRingBuffer.space_left = fOriginalSpaceLeft;
	}

	release_lock(&fRingBuffer.lock);
}


void
QueueCommands::Put(struct command &command, size_t size)
{
	if (fFailed || (size % sizeof(uint32)) != 0) {
		fFailed = true;
		return;
	}

	uint32 count = size / sizeof(uint32);
	uint32 reservedCount = (count + 1) & ~1;
	uint32* data = command.Data();

	MakeSpace(reservedCount);
	if (fFailed)
		return;

	for (uint32 i = 0; i < count; i++)
		Write(data[i]);

	// Intel command packets must leave the next packet 8-byte aligned.
	if ((count & 1) != 0)
		Write(COMMAND_NOOP);
}


void
QueueCommands::PutFlush()
{
	MakeSpace(2);
	if (fFailed)
		return;

	Write(COMMAND_FLUSH);
	Write(COMMAND_NOOP);
}


void
QueueCommands::PutWaitFor(uint32 event)
{
	MakeSpace(2);
	if (fFailed)
		return;

	Write(COMMAND_WAIT_FOR_EVENT | event);
	Write(COMMAND_NOOP);
}


void
QueueCommands::PutOverlayFlip(uint32 mode, bool updateCoefficients)
{
	MakeSpace(2);
	if (fFailed)
		return;

	Write(COMMAND_OVERLAY_FLIP | mode);

	uint32 registers;
	// G33 does not need a physical address for the overlay registers
	if (intel_uses_physical_overlay(*gInfo->shared_info))
		registers = gInfo->shared_info->physical_overlay_registers;
	else
		registers = gInfo->shared_info->overlay_offset;

	Write(registers | (updateCoefficients ? OVERLAY_UPDATE_COEFFICIENTS : 0));
}


void
QueueCommands::MakeSpace(uint32 size)
{
	ASSERT((size & 1) == 0);

	if (fFailed)
		return;

	// Write() wraps with a power-of-two mask. Refuse malformed or disabled
	// rings rather than allowing a bad size to corrupt command memory.
	if (fRingBuffer.base == NULL || fRingBuffer.size < 8
		|| (fRingBuffer.size & (fRingBuffer.size - 1)) != 0
		|| size * sizeof(uint32) >= fRingBuffer.size) {
		ERROR("invalid or disabled command ring buffer\n");
		fFailed = true;
		return;
	}

	size *= sizeof(uint32);
	bigtime_t start = system_time();

	while (fRingBuffer.space_left < size) {
		// wait until more space is free
		uint32 head = read32(fRingBuffer.register_base + RING_BUFFER_HEAD)
			& INTEL_RING_BUFFER_HEAD_MASK;

		if (head <= fRingBuffer.position)
			head += fRingBuffer.size;

		fRingBuffer.space_left = head - fRingBuffer.position;

		if (fRingBuffer.space_left < size) {
			if (system_time() > start + 1000000LL) {
				ERROR("engine stalled, head %" B_PRIx32 "\n", head);
				fFailed = true;
				return;
			}
			spin(10);
		}
	}

	fRingBuffer.space_left -= size;
}


void
QueueCommands::Write(uint32 data)
{
	if (fFailed)
		return;

	uint32 *target = (uint32 *)(fRingBuffer.base + fRingBuffer.position);
	*target = data;

	fRingBuffer.position = (fRingBuffer.position + sizeof(uint32))
		& (fRingBuffer.size - 1);
}


//	#pragma mark -


void
uninit_ring_buffer(ring_buffer &ringBuffer)
{
	if (ringBuffer.size == 0 || ringBuffer.register_base == 0)
		return;

	// Stop hardware before destroying the software lock.
	write32(ringBuffer.register_base + RING_BUFFER_CONTROL, 0);
	uninit_lock(&ringBuffer.lock);
}


void
setup_ring_buffer(ring_buffer &ringBuffer, const char* name)
{
	TRACE("Setup ring buffer %s, offset %lx, size %lx\\n", name,
		ringBuffer.offset, ringBuffer.size);

	// Refuse missing/malformed allocations before touching MMIO or
	// underflowing the encoded ring-size field.
	if (ringBuffer.base == NULL || ringBuffer.register_base == 0
		|| ringBuffer.size < 2 * B_PAGE_SIZE
		|| (ringBuffer.size & (ringBuffer.size - 1)) != 0) {
		ringBuffer.size = 0;
		return;
	}

	if (init_lock(&ringBuffer.lock, name) < B_OK) {
		write32(ringBuffer.register_base + RING_BUFFER_CONTROL, 0);
		ringBuffer.size = 0;
		return;
	}

	uint32 ring = ringBuffer.register_base;
	ringBuffer.position = 0;
	ringBuffer.space_left = ringBuffer.size;

	write32(ring + RING_BUFFER_CONTROL, 0);
	write32(ring + RING_BUFFER_HEAD, 0);
	write32(ring + RING_BUFFER_TAIL, 0);
	write32(ring + RING_BUFFER_START, ringBuffer.offset);
	write32(ring + RING_BUFFER_CONTROL,
		((ringBuffer.size - B_PAGE_SIZE) & INTEL_RING_BUFFER_SIZE_MASK)
		| INTEL_RING_BUFFER_ENABLED);
}


// Haswell BLT packets must use BCS, never the render command streamer.
static ring_buffer*
get_2d_ring_buffer()
{
	intel_shared_info& info = *gInfo->shared_info;
	if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		ring_buffer& blitter = info.blitter_ring_buffer;
		if (blitter.base == NULL || blitter.size == 0)
			return NULL;
		return &blitter;
	}

	return &info.primary_ring_buffer;
}


//	#pragma mark - engine management


/*! Return number of hardware engines */
uint32
intel_accelerant_engine_count(void)
{
	CALLED();

	// Do not advertise a Haswell 2D engine unless its independent BCS ring
	// was allocated and successfully initialized.
	if (get_2d_ring_buffer() == NULL)
		return 0;

	return 1;
}


status_t
intel_acquire_engine(uint32 capabilities, uint32 maxWait, sync_token* syncToken,
	engine_token** _engineToken)
{
	CALLED();
	if (get_2d_ring_buffer() == NULL)
		return B_NOT_SUPPORTED;

	*_engineToken = &sEngineToken;

	if (acquire_lock(&gInfo->shared_info->engine_lock) != B_OK)
		return B_ERROR;

	if (syncToken)
		intel_sync_to_token(syncToken);

	return B_OK;
}


status_t
intel_release_engine(engine_token* engineToken, sync_token* syncToken)
{
	CALLED();
	if (syncToken != NULL)
		syncToken->engine_id = engineToken->engine_id;

	release_lock(&gInfo->shared_info->engine_lock);
	return B_OK;
}


void
intel_wait_engine_idle(void)
{
	CALLED();

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;

	{
		QueueCommands queue(*ring);
		queue.PutFlush();
	}

	bigtime_t start = system_time();
	uint32 head, tail;
	while (true) {
		head = read32(ring->register_base + RING_BUFFER_HEAD)
			& INTEL_RING_BUFFER_HEAD_MASK;
		tail = read32(ring->register_base + RING_BUFFER_TAIL)
			& INTEL_RING_BUFFER_HEAD_MASK;

		if (head == tail)
			break;

		if (system_time() > start + 1000000LL) {
			ERROR("BLT engine locked up, head %" B_PRIx32
				", tail %" B_PRIx32 "\\n", head, tail);
			break;
		}

		spin(10);
	}
}



status_t
intel_get_sync_token(engine_token* engineToken, sync_token* syncToken)
{
	CALLED();
	return B_OK;
}


status_t
intel_sync_to_token(sync_token* syncToken)
{
	CALLED();
	intel_wait_engine_idle();
	return B_OK;
}


//	#pragma mark - engine acceleration


// BLT packet coordinates are 16-bit and use an exclusive right/bottom edge.
// Reject rectangles whose exclusive edge cannot be represented instead of
// allowing the packet fields to wrap around to the opposite side of the
// framebuffer.
static bool
can_encode_blit(const blit_params& params)
{
	uint32 width = (uint32)params.width + 1;
	uint32 height = (uint32)params.height + 1;

	return (uint32)params.dest_left + width <= 0xffff
		&& (uint32)params.dest_top + height <= 0xffff
		&& (uint32)params.src_left + width <= 0xffff
		&& (uint32)params.src_top + height <= 0xffff;
}


static bool
can_encode_fill(const fill_rect_params& params)
{
	return params.left <= params.right && params.top <= params.bottom
		&& (uint32)params.right + 1 <= 0xffff
		&& (uint32)params.bottom + 1 <= 0xffff;
}


void
intel_screen_to_screen_blit(engine_token* token, blit_params* params,
	uint32 count)
{
	if (params == NULL || count == 0)
		return;

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;
	QueueCommands queue(*ring);

	for (uint32 i = 0; i < count; i++) {
		if (!can_encode_blit(params[i])) {
			ERROR("skipping BLT with unrepresentable coordinates\n");
			continue;
		}

		xy_source_blit_command blit;
		blit.source_left = params[i].src_left;
		blit.source_top = params[i].src_top;
		blit.dest_left = params[i].dest_left;
		blit.dest_top = params[i].dest_top;
		blit.dest_right = params[i].dest_left + params[i].width + 1;
		blit.dest_bottom = params[i].dest_top + params[i].height + 1;

		queue.Put(blit, sizeof(blit));
	}
}


void
intel_fill_rectangle(engine_token* token, uint32 color,
	fill_rect_params* params, uint32 count)
{
	if (params == NULL || count == 0)
		return;

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;
	QueueCommands queue(*ring);

	for (uint32 i = 0; i < count; i++) {
		if (!can_encode_fill(params[i])) {
			ERROR("skipping fill with unrepresentable coordinates\n");
			continue;
		}

		xy_color_blit_command blit(false);
		blit.dest_left = params[i].left;
		blit.dest_top = params[i].top;
		blit.dest_right = params[i].right + 1;
		blit.dest_bottom = params[i].bottom + 1;
		blit.color = color;

		queue.Put(blit, sizeof(blit));
	}
}


void
intel_invert_rectangle(engine_token* token, fill_rect_params* params,
	uint32 count)
{
	if (params == NULL || count == 0)
		return;

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;
	QueueCommands queue(*ring);

	for (uint32 i = 0; i < count; i++) {
		if (!can_encode_fill(params[i])) {
			ERROR("skipping invert with unrepresentable coordinates\n");
			continue;
		}

		xy_color_blit_command blit(true);
		blit.dest_left = params[i].left;
		blit.dest_top = params[i].top;
		blit.dest_right = params[i].right + 1;
		blit.dest_bottom = params[i].bottom + 1;
		blit.color = 0xffffffff;

		queue.Put(blit, sizeof(blit));
	}
}


void
intel_fill_span(engine_token* token, uint32 color, uint16* _params,
	uint32 count)
{
	struct params {
		uint16	top;
		uint16	left;
		uint16	right;
	} *params = (struct params*)_params;

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;
	QueueCommands queue(*ring);

	xy_setup_mono_pattern_command setup;
	setup.background_color = color;
	setup.pattern = 0;
	queue.Put(setup, sizeof(setup));

	for (uint32 i = 0; i < count; i++) {
		xy_scanline_blit_command blit;
		blit.dest_left = params[i].left;
		blit.dest_top = params[i].top;
		blit.dest_right = params[i].right;
		blit.dest_bottom = params[i].top;
	}
}
