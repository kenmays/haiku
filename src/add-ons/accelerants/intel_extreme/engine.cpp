/*
 * Copyright 2006-2007, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include <Debug.h>
#include <unistd.h>
#include <string.h>

#include "accelerant.h"
#include "accelerant_protos.h"
#include "commands.h"
#include "haswell_blt_validation.h"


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

static bool cpu_framebuffer_is_valid(uint8** _frameBuffer,
	uint32* _bytesPerPixel);
static haswell_blt_surface current_haswell_blt_surface();


QueueCommands::QueueCommands(ring_buffer &ring)
	:
	fRingBuffer(ring),
	fOriginalPosition(0),
	fOriginalSpaceLeft(0),
	fFailed(false),
	fLockAcquired(false),
	fFenceSequence(0)
{
	if (fRingBuffer.base == NULL || fRingBuffer.register_base == 0
		|| fRingBuffer.size < 8
		|| (fRingBuffer.size & (fRingBuffer.size - 1)) != 0) {
		fFailed = true;
		return;
	}

	if (acquire_lock(&fRingBuffer.lock) != B_OK) {
		fFailed = true;
		return;
	}

	fLockAcquired = true;
	if (&fRingBuffer == &gInfo->shared_info->blitter_ring_buffer
		&& gInfo->shared_info->blitter_ring_failed) {
		release_lock(&fRingBuffer.lock);
		fLockAcquired = false;
		fFailed = true;
		return;
	}
	fOriginalPosition = fRingBuffer.position;
	fOriginalSpaceLeft = fRingBuffer.space_left;
}


QueueCommands::~QueueCommands()
{
	if (!fLockAcquired)
		return;

	bool isBlitterRing
		= &fRingBuffer == &gInfo->shared_info->blitter_ring_buffer;
	intel_shared_info& info = *gInfo->shared_info;
	if (isBlitterRing && info.blitter_ring_failed)
		fFailed = true;

	if (!fFailed && isBlitterRing && fFenceSequence == 0) {
		// Every visible BCS tail must end with its own QWord completion record.
		// Do not rely on a later ReleaseEngine call: a client can exit
		// after publishing this batch's tail.
		uint64 sequence = info.blitter_sync_sequence + 1;
		if (sequence == 0) {
			fFailed = true;
		} else {
			mi_flush_dw_qword_command fence(
				info.blitter_sync_page_offset, sequence);
			Put(fence, sizeof(fence));
			if (!fFailed) {
				fFenceSequence = sequence;
				info.blitter_sync_sequence = sequence;
			}
		}
	}

	if (!fFailed) {
		if (fRingBuffer.position & 0x07)
			Write(COMMAND_NOOP);

		// Flush command writes before the kernel records their lifetime and
		// before the hardware is given the new tail.
		int32 flush = 0;
		atomic_add(&flush, 0);

		// Publish the completion target before exposing the tail. If the
		// process dies between these operations, teardown waits for a fence
		// that never executes and pins the aperture instead of freeing live
		// GPU memory. If publication fails, no new commands reach hardware.
		if (isBlitterRing && fFenceSequence != 0) {
			intel_publish_bcs_sequence publish;
			publish.magic = INTEL_PRIVATE_DATA_MAGIC;
			publish.sequence = fFenceSequence;
			bool fencePublished = ioctl(gInfo->device,
				INTEL_PUBLISH_BCS_SEQUENCE, &publish, sizeof(publish)) == B_OK;
			if (!fencePublished)
				fFailed = true;
		}
	}

	if (!fFailed) {
		write32(fRingBuffer.register_base + RING_BUFFER_TAIL,
			fRingBuffer.position);
	} else {
		// No tail was published, so this batch is not visible to the GPU.
		fRingBuffer.position = fOriginalPosition;
		fRingBuffer.space_left = fOriginalSpaceLeft;
		if (isBlitterRing) {
			info.blitter_ring_failed = true;
			uint32 control = fRingBuffer.register_base
				+ RING_BUFFER_CONTROL;
			write32(control, 0);
			(void)read32(control);
			ERROR("unable to publish a safe BCS batch; ring disabled\n");
		}
	}

	release_lock(&fRingBuffer.lock);
	fLockAcquired = false;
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

		uint32 available = head - fRingBuffer.position;
		// Keep the same guard gap used by setup_ring_buffer(). Without it,
		// a full ring can wrap TAIL onto HEAD and look empty to hardware.
		fRingBuffer.space_left = available > 8 ? available - 8 : 0;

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
		if (ringBuffer.register_base != 0)
			write32(ringBuffer.register_base + RING_BUFFER_CONTROL, 0);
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
	// Keep one cache-line-sized guard gap so HEAD == TAIL cannot mean
	// both empty and completely full after wraparound.
	ringBuffer.space_left = ringBuffer.size - 8;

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
		if (blitter.base == NULL || blitter.size == 0
			|| !info.blitter_sync_page_allocated
			|| info.blitter_ring_failed
			|| info.graphics_memory == NULL
			|| info.blitter_sync_page_offset == 0
			// The QWord post-sync destination must be aligned and have
			// address bit 5 clear on Haswell.
			|| !intel_haswell_bcs_fence_address_valid(
				info.blitter_sync_page_offset)
			|| info.graphics_memory_size < 8
			|| info.blitter_sync_page_offset > info.graphics_memory_size - 8)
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

	// Haswell 2D operations are deliberately CPU-only. They do not depend on
	// the BCS ring, its command memory, or its completion page.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return cpu_framebuffer_is_valid() ? 1 : 0;

	return get_2d_ring_buffer() != NULL ? 1 : 0;
}


status_t
intel_acquire_engine(uint32 capabilities, uint32 maxWait, sync_token* syncToken,
	engine_token** _engineToken)
{
	CALLED();
	if (_engineToken == NULL)
		return B_BAD_VALUE;

	*_engineToken = NULL;

	bool haswellCpu = gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS);
	if (haswellCpu) {
		if (!cpu_framebuffer_is_valid())
			return B_NOT_SUPPORTED;
	} else if (get_2d_ring_buffer() == NULL) {
		return B_NOT_SUPPORTED;
	}

	// CPU operations are synchronous and serialized by engine_lock. Older
	// generations retain their existing command-stream synchronization.
	if (!haswellCpu && syncToken) {
		status_t status = intel_sync_to_token(syncToken);
		if (status < B_OK)
			return status;
	}

	if (acquire_lock(&gInfo->shared_info->engine_lock) != B_OK)
		return B_ERROR;

	*_engineToken = &sEngineToken;
	return B_OK;
}


static void disable_haswell_blitter(ring_buffer& ring);


// Submit a single Haswell BCS QWord post-sync completion record.
static status_t
submit_haswell_sync_fence(uint64* _sequence)
{
	intel_shared_info& info = *gInfo->shared_info;
	if (!info.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return B_NOT_SUPPORTED;

	uint64 sequence = 0;
	bool queued = false;
	{
		QueueCommands queue(*ring);
		if (queue.IsValid()) {
			sequence = info.blitter_sync_sequence + 1;
			if (sequence != 0) {
				// One MI_FLUSH_DW writes the entire sequence as a QWord.
				// The hardware completion record cannot expose a half-updated
				// sequence to the kernel waiter.
				mi_flush_dw_qword_command fence(
					info.blitter_sync_page_offset, sequence);
				queue.Put(fence, sizeof(fence));
				queued = queue.IsValid();
				if (queued)
					queue.SetHaswellFenceSequence(sequence);
			}

			if (queued) {
				// Publish the sequence while still holding the same lock
				// that protects the BCS ring, before readers can snapshot it.
				info.blitter_sync_sequence = sequence;
			}
		}
	}

	if (!queued) {
		disable_haswell_blitter(*ring);
		return B_ERROR;
	}

	// QueueCommands publishes the sequence before releasing the ring lock.
	if (info.blitter_ring_failed)
		return B_ERROR;

	if (_sequence != NULL)
		*_sequence = sequence;
	return B_OK;
}


static void
disable_haswell_blitter(ring_buffer& ring)
{
	intel_shared_info& info = *gInfo->shared_info;
	// Block new QueueCommands owners before waiting for the current owner to
	// release the ring lock.
	info.blitter_ring_failed = true;
	if (acquire_lock(&ring.lock) != B_OK)
		return;

	// Fail closed instead of allowing later submissions to reuse a ring
	// whose completion record did not advance.
	uint32 control = ring.register_base + RING_BUFFER_CONTROL;
	write32(control, 0);
	(void)read32(control);
	release_lock(&ring.lock);
}


// Read the hardware-written QWord without requiring an aligned 64-bit CPU
// load. MI_FLUSH_DW performs one QWord post-sync store, so high/low/high
// sampling detects an update that crosses the two 32-bit CPU reads.
static uint64
read_haswell_sync_value(const intel_shared_info& info)
{
	volatile const uint32* words = (volatile const uint32*)(
		info.graphics_memory + info.blitter_sync_page_offset);
	uint32 highBefore;
	uint32 low;
	uint32 highAfter;
	uint64 value;
	do {
		highBefore = words[1];
		low = words[0];
		highAfter = words[1];
	} while (!intel_haswell_bcs_sync_value_sample(highBefore, low,
		highAfter, &value));

	return value;
}


static status_t
wait_for_haswell_sync_fence(uint64 sequence)
{
	intel_shared_info& info = *gInfo->shared_info;
	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return B_NOT_SUPPORTED;
	if (sequence == 0)
		return B_OK;

	// Snapshot the highest sequence that has actually been queued.
	if (acquire_lock(&ring->lock) != B_OK)
		return B_ERROR;
	uint64 submitted = info.blitter_sync_sequence;
	release_lock(&ring->lock);
	if (sequence > submitted)
		return B_BAD_VALUE;

	bigtime_t start = system_time();
	uint64 completed;
	while ((completed = read_haswell_sync_value(info)) < sequence) {
		if (system_time() > start + 1000000LL) {
			ERROR("BCS sync fence timed out: wanted %" B_PRIu64
				", completed %" B_PRIu64 "\n", sequence, completed);
			disable_haswell_blitter(*ring);
			return B_TIMED_OUT;
		}
		spin(10);
	}

	return B_OK;
}


status_t
intel_release_engine(engine_token* engineToken, sync_token* syncToken)
{
	CALLED();
	if (engineToken != &sEngineToken)
		return B_BAD_VALUE;

	status_t status = B_OK;
	if (syncToken != NULL) {
		syncToken->engine_id = engineToken->engine_id;
		syncToken->counter = 0;
	}
	// Haswell rendering is CPU-side. Drain write-combining stores before
	// publishing completion by releasing the shared engine lock.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		int32 memoryBarrier = 0;
		atomic_add(&memoryBarrier, 0);
	}
	release_lock(&gInfo->shared_info->engine_lock);
	return status;
}


static status_t
wait_for_engine_idle(void)
{
	CALLED();

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return B_NOT_SUPPORTED;

	bool flushQueued;
	{
		QueueCommands queue(*ring);
		queue.PutFlush();
		flushQueued = queue.IsValid();
	}
	if (!flushQueued) {
		ERROR("unable to queue BCS flush; engine idle state is unknown\n");
		return B_ERROR;
	}

	bigtime_t start = system_time();
	uint32 head, tail;
	while (true) {
		head = read32(ring->register_base + RING_BUFFER_HEAD)
			& INTEL_RING_BUFFER_HEAD_MASK;
		tail = read32(ring->register_base + RING_BUFFER_TAIL)
			& INTEL_RING_BUFFER_HEAD_MASK;

		if (head == tail)
			return B_OK;

		if (system_time() > start + 1000000LL) {
			ERROR("BLT engine timed out, head %" B_PRIx32
				", tail %" B_PRIx32 "\n", head, tail);
			return B_TIMED_OUT;
		}

		spin(10);
	}
}


status_t
intel_wait_engine_idle_status(void)
{
	intel_shared_info& info = *gInfo->shared_info;
	if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		// CPU drawing routines finish their stores before returning. Drain
		// write-combining buffers before reporting the engine idle.
		int32 memoryBarrier = 0;
		atomic_add(&memoryBarrier, 0);
		return B_OK;
	}

	return wait_for_engine_idle();
}


void
intel_wait_engine_idle(void)
{
	(void)intel_wait_engine_idle_status();
}


status_t
intel_get_sync_token(engine_token* engineToken, sync_token* syncToken)
{
	CALLED();
	if (engineToken != &sEngineToken || syncToken == NULL)
		return B_BAD_VALUE;

	syncToken->engine_id = engineToken->engine_id;
	syncToken->counter = 0;

	// Haswell CPU operations are synchronous; counter zero is the
	// completed token. No BCS fence packet is emitted.
	return B_OK;
}


status_t
intel_sync_to_token(sync_token* syncToken)
{
	CALLED();
	if (syncToken == NULL)
		return B_BAD_VALUE;

	// Tokens from another engine do not refer to this command stream.
	if (syncToken->engine_id != sEngineToken.engine_id)
		return B_OK;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return B_OK;

	return wait_for_engine_idle();
}


//	#pragma mark - engine acceleration


// Build the pure validator's description from the active Haswell surface.
static haswell_blt_surface
current_haswell_blt_surface()
{
	intel_shared_info& info = *gInfo->shared_info;
	haswell_blt_surface surface;
	surface.bits_per_pixel = info.bits_per_pixel == 15
		? 16 : info.bits_per_pixel;
	surface.virtual_width = info.current_mode.virtual_width;
	surface.virtual_height = info.current_mode.virtual_height;
	surface.pitch = info.bytes_per_row;
	surface.frame_buffer_offset = info.frame_buffer_offset;
	surface.graphics_memory_size = info.graphics_memory_size;
	return surface;
}

// The HD 4600 2D engine is intentionally CPU-only. Validate the active
// linear framebuffer mapping before touching it; tiled surfaces and formats
// not covered by the CPU raster routines are rejected rather than guessed.
static bool
cpu_framebuffer_is_valid(uint8** _frameBuffer = NULL,
	uint32* _bytesPerPixel = NULL)
{
	intel_shared_info& info = *gInfo->shared_info;
	if (info.graphics_memory == NULL || info.frame_buffer == 0)
		return false;

	uint32 bitsPerPixel = info.bits_per_pixel;
	if (bitsPerPixel == 15)
		bitsPerPixel = 16;
	if (bitsPerPixel != 8 && bitsPerPixel != 16 && bitsPerPixel != 32)
		return false;

	if (info.frame_buffer_offset > info.graphics_memory_size
		|| (addr_t)info.graphics_memory > (addr_t)-1
			- info.frame_buffer_offset
		|| (uint8*)info.frame_buffer
			!= info.graphics_memory + info.frame_buffer_offset) {
		return false;
	}

	haswell_blt_surface surface = current_haswell_blt_surface();
	surface.bits_per_pixel = bitsPerPixel;
	if (!haswell_blt_surface_is_valid(surface))
		return false;

	if (_frameBuffer != NULL)
		*_frameBuffer = (uint8*)info.frame_buffer;
	if (_bytesPerPixel != NULL)
		*_bytesPerPixel = bitsPerPixel / 8;
	return true;
}


static void
cpu_blit(const blit_params& params)
{
	uint8* frameBuffer;
	uint32 bytesPerPixel;
	if (!cpu_framebuffer_is_valid(&frameBuffer, &bytesPerPixel)
		|| !haswell_blt_copy_is_valid(current_haswell_blt_surface(),
			params.src_left, params.src_top, params.dest_left, params.dest_top,
			params.width, params.height)) {
		return;
	}

	uint32 rowBytes = ((uint32)params.width + 1) * bytesPerPixel;
	uint32 rows = (uint32)params.height + 1;
	uint8* source = frameBuffer + (uint32)params.src_top
		* gInfo->shared_info->bytes_per_row
		+ (uint32)params.src_left * bytesPerPixel;
	uint8* destination = frameBuffer + (uint32)params.dest_top
		* gInfo->shared_info->bytes_per_row
		+ (uint32)params.dest_left * bytesPerPixel;

	// memmove handles horizontal overlap within each row. Reverse row order
	// when moving a rectangle downward over itself, just like 2D memmove.
	int32 row = 0;
	int32 end = (int32)rows;
	int32 step = 1;
	if (params.dest_top > params.src_top
		&& params.dest_top < (uint32)params.src_top + rows) {
		row = (int32)rows - 1;
		end = -1;
		step = -1;
	}

	for (; row != end; row += step) {
		memmove(destination + row * gInfo->shared_info->bytes_per_row,
			source + row * gInfo->shared_info->bytes_per_row, rowBytes);
	}
}


static void
cpu_fill(const fill_rect_params& rect, uint32 color, bool invert)
{
	uint8* frameBuffer;
	uint32 bytesPerPixel;
	if (!cpu_framebuffer_is_valid(&frameBuffer, &bytesPerPixel)
		|| !haswell_blt_rectangle_is_valid(current_haswell_blt_surface(),
			rect.left, rect.top, rect.right, rect.bottom)) {
		return;
	}

	uint8* row = frameBuffer + (uint32)rect.top
		* gInfo->shared_info->bytes_per_row
		+ (uint32)rect.left * bytesPerPixel;
	uint32 width = (uint32)rect.right - rect.left + 1;
	for (uint32 y = rect.top; y <= rect.bottom; y++) {
		if (bytesPerPixel == 1) {
			uint8* pixel = (uint8*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? (uint8)~pixel[x] : (uint8)color;
		} else if (bytesPerPixel == 2) {
			uint16* pixel = (uint16*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? (uint16)~pixel[x] : (uint16)color;
		} else {
			uint32* pixel = (uint32*)row;
			for (uint32 x = 0; x < width; x++)
				pixel[x] = invert ? ~pixel[x] : color;
		}
		row += gInfo->shared_info->bytes_per_row;
	}
}


static void
cpu_fill_span(uint16 top, uint16 left, uint16 right, uint32 color)
{
	fill_rect_params rect;
	rect.left = left;
	rect.top = top;
	rect.right = right;
	rect.bottom = top;
	cpu_fill(rect, color, false);
}



// BLT packet coordinates are 16-bit and use an exclusive right/bottom edge.
// Haswell additionally validates the complete linear surface and virtual
// framebuffer bounds using the pure helpers covered by unit tests.
static bool
can_encode_blit(const blit_params& params)
{
	uint32 width = (uint32)params.width + 1;
	uint32 height = (uint32)params.height + 1;
	uint32 destRight = (uint32)params.dest_left + width;
	uint32 destBottom = (uint32)params.dest_top + height;
	uint32 sourceRight = (uint32)params.src_left + width;
	uint32 sourceBottom = (uint32)params.src_top + height;

	if (destRight > 0xffff || destBottom > 0xffff
		|| sourceRight > 0xffff || sourceBottom > 0xffff) {
		return false;
	}

	intel_shared_info& info = *gInfo->shared_info;
	if (!info.device_type.InGroup(INTEL_GROUP_HAS))
		return true;

	return haswell_blt_copy_is_valid(current_haswell_blt_surface(),
		params.src_left, params.src_top, params.dest_left, params.dest_top,
		params.width, params.height);
}


static bool
can_encode_fill(const fill_rect_params& params)
{
	if (params.left > params.right || params.top > params.bottom
		|| (uint32)params.right + 1 > 0xffff
		|| (uint32)params.bottom + 1 > 0xffff) {
		return false;
	}

	intel_shared_info& info = *gInfo->shared_info;
	if (!info.device_type.InGroup(INTEL_GROUP_HAS))
		return true;

	return haswell_blt_rectangle_is_valid(current_haswell_blt_surface(),
		params.left, params.top, params.right, params.bottom);
}

void
intel_screen_to_screen_blit(engine_token* token, blit_params* params,
	uint32 count)
{
	if (params == NULL || count == 0)
		return;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		for (uint32 i = 0; i < count; i++)
			cpu_blit(params[i]);
		return;
	}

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

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		for (uint32 i = 0; i < count; i++)
			cpu_fill(params[i], color, false);
		return;
	}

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

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		for (uint32 i = 0; i < count; i++)
			cpu_fill(params[i], 0, true);
		return;
	}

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
	struct span_params {
		uint16	top;
		uint16	left;
		uint16	right;
	} *params = (struct span_params*)_params;

	if (params == NULL || count == 0)
		return;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		for (uint32 i = 0; i < count; i++)
			cpu_fill_span(params[i].top, params[i].left, params[i].right,
				color);
		return;
	}

	ring_buffer* ring = get_2d_ring_buffer();
	if (ring == NULL)
		return;
	QueueCommands queue(*ring);

	// A span is a one-row inclusive interval in Haiku's engine ABI. Encode it
	// as a one-row XY_COLOR_BLT instead of XY_SCANLINES_BLT: this avoids the
	// latter's separate mono-pattern state and scanline packet semantics.
	for (uint32 i = 0; i < count; i++) {
		fill_rect_params rect;
		rect.left = params[i].left;
		rect.top = params[i].top;
		rect.right = params[i].right;
		rect.bottom = params[i].top;

		if (!can_encode_fill(rect)) {
			ERROR("skipping span with unrepresentable coordinates\n");
			continue;
		}

		xy_color_blit_command blit(false);
		blit.dest_left = rect.left;
		blit.dest_top = rect.top;
		blit.dest_right = rect.right + 1;
		blit.dest_bottom = rect.top + 1;
		blit.color = color;
		queue.Put(blit, sizeof(blit));
	}
}
