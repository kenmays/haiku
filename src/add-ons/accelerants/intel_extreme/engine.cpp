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
#include "haswell_cpu_raster.h"
#include "intel_linear_scanout_validation.h"
#include "intel_legacy_scanout_validation.h"
#include "intel_gen8plus_scanout_validation.h"
#include "intel_gen12_scanout_validation.h"
#include "PanelFitter.h"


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

static bool cpu_framebuffer_is_valid(uint8** _frameBuffer = NULL,
	uint32* _bytesPerPixel = NULL);
static haswell_blt_surface current_haswell_blt_surface();


QueueCommands::QueueCommands(ring_buffer &ring)
	:
	fRingBuffer(ring),
	fOriginalPosition(0),
	fOriginalSpaceLeft(0),
	fFailed(false),
	fLockAcquired(false)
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
	fOriginalPosition = fRingBuffer.position;
	fOriginalSpaceLeft = fRingBuffer.space_left;
}


QueueCommands::~QueueCommands()
{
	if (!fLockAcquired)
		return;

	if (!fFailed) {
		if (fRingBuffer.position & 0x07)
			Write(COMMAND_NOOP);

		// Ensure CPU command writes are visible before publishing the tail.
		int32 memoryBarrier = 0;
		atomic_add(&memoryBarrier, 0);
		write32(fRingBuffer.register_base + RING_BUFFER_TAIL,
			fRingBuffer.position);
	} else {
		fRingBuffer.position = fOriginalPosition;
		fRingBuffer.space_left = fOriginalSpaceLeft;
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

	// Stop command fetches before destroying the software lock. The
	// Iron Lake PRM defines bit 0 as Ring Buffer Enable and permits disabling
	// the ring even when instructions are pending. Read back the control
	// register to flush the posted MMIO write before teardown continues.
	uint32 controlRegister
		= ringBuffer.register_base + RING_BUFFER_CONTROL;
	write32(controlRegister, 0);
	if ((read32(controlRegister) & INTEL_RING_BUFFER_ENABLED) != 0) {
		ERROR("command ring did not disable; retaining its backing allocation.\n");
	}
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


// 2D drawing is deliberately CPU-only on every Intel generation supported
// by this accelerant. The primary ring remains available to display command
// users, but is never exposed as a 2D drawing engine.


//	#pragma mark - engine management


/*! Return number of available synchronous software 2D engines */
uint32
intel_accelerant_engine_count(void)
{
	CALLED();

	// Every generation uses the same synchronous CPU raster fallback.
	return cpu_framebuffer_is_valid() ? 1 : 0;
}


status_t
intel_acquire_engine(uint32 capabilities, uint32 maxWait, sync_token* syncToken,
	engine_token** _engineToken)
{
	CALLED();
	if (_engineToken == NULL)
		return B_BAD_VALUE;

	*_engineToken = NULL;

	// Engine hooks can be queried during accelerant startup and teardown.
	// Do not dereference shared state until initialization has published it.
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return B_ERROR;

	if (syncToken != NULL) {
		status_t status = intel_sync_to_token(syncToken);
		if (status < B_OK)
			return status;
	}

	// Acquire the same lock used by modesets and viewport changes before
	// validating shared framebuffer metadata. Otherwise a modeset could
	// replace the allocation between validation and lock acquisition.
	if (acquire_lock(&gInfo->shared_info->engine_lock) != B_OK)
		return B_ERROR;

	// All Intel generations use synchronous CPU rendering. Reject surfaces
	// that cannot be safely addressed by the linear CPU raster implementation.
	if (!cpu_framebuffer_is_valid()) {
		release_lock(&gInfo->shared_info->engine_lock);
		return B_NOT_SUPPORTED;
	}

	*_engineToken = &sEngineToken;
	return B_OK;
}


status_t
intel_release_engine(engine_token* engineToken, sync_token* syncToken)
{
	CALLED();
	if (engineToken != &sEngineToken)
		return B_BAD_VALUE;

	// A late release callback must not dereference shared state after
	// accelerant teardown has unpublished it. The teardown path owns lock
	// destruction; there is no valid shared lock to release in this state.
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return B_ERROR;

	status_t status = B_OK;
	// CPU rendering is synchronous. Drain write-combining framebuffer stores
	// before publishing completion or releasing the engine lock.
	asm volatile("sfence" ::: "memory");
	if (syncToken != NULL) {
		syncToken->engine_id = engineToken->engine_id;
		syncToken->counter = 0;
	}
	release_lock(&gInfo->shared_info->engine_lock);
	return status;
}


status_t
intel_wait_engine_idle_status(void)
{
	// CPU rendering is synchronous. Order framebuffer stores before reporting
	// the 2D engine idle (WC and UC mappings are both supported by policy).
	asm volatile("sfence" ::: "memory");
	return B_OK;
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

	// CPU operations on every generation are synchronous; counter zero is
	// the completed token. No GPU command or BCS fence is emitted.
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

	// There is no asynchronous 2D GPU queue to drain.
	return B_OK;
}


//	#pragma mark - engine acceleration


// Build the CPU raster validator's description from the active framebuffer surface.
static haswell_blt_surface
current_haswell_blt_surface()
{
	intel_shared_info& info = *gInfo->shared_info;
	haswell_blt_surface surface;
	// Haiku's 15-bit RGB mode is stored in 16-bit framebuffer words.
	surface.bits_per_pixel = info.bits_per_pixel == 15
		? 16 : info.bits_per_pixel;
	surface.virtual_width = info.current_mode.virtual_width;
	surface.virtual_height = info.current_mode.virtual_height;
	surface.pitch = info.bytes_per_row;
	surface.frame_buffer_offset = info.frame_buffer_offset;
	surface.graphics_memory_size = info.graphics_memory_size;
	return surface;
}

// Intel Extreme 2D rendering is intentionally CPU-only on every generation.
// Validate the active linear framebuffer mapping before touching it; formats
// not covered by the CPU raster routines are rejected rather than guessed.
// Gen4+ primary planes use a surface base plus a linear display offset.
// The validator covers 965/G45, Iron Lake, Sandy Bridge, Ivy Bridge, and
// ValleyView. Iron Lake additionally requires Trickle_Feed_Enable on each
// active primary plane; desktop admission also requires the separate UC
// aperture and chipset-flush-page checks below.
// Verify every active primary plane is actually in linear mode before
// exposing the framebuffer to CPU raster operations. Pipe::Enable() clears
// the tile-mode field; these readbacks ensure that programming took effect.
static bool
gen4plus_scanout_is_linear(const intel_shared_info& info,
	uint32 bytesPerPixel, bool hasPipeC)
{
	if (bytesPerPixel == 0)
		return false;

	if (info.device_type.InGroup(INTEL_GROUP_ILK)
		&& (info.bytes_per_row == 0 || info.bytes_per_row > 32 * 1024
			|| (info.bytes_per_row & 63) != 0
			|| (info.frame_buffer_offset & (B_PAGE_SIZE - 1)) != 0)) {
		return false;
	}

	// 965/G45 linear primary surfaces require a 128 KB-aligned surface base.
	if ((info.device_type.InGroup(INTEL_GROUP_96x)
			|| info.device_type.InGroup(INTEL_GROUP_G4x))
		&& (info.frame_buffer_offset & ((128 * 1024) - 1)) != 0) {
		return false;
	}

	const uint32 planeOffsets[] = {
		0, INTEL_PLANE_OFFSET, INTEL_PLANE_OFFSET * 2
	};
	uint32 planeCount = hasPipeC ? 3 : 2;
	uint64 surfaceSize = (uint64)info.bytes_per_row
		* info.current_mode.virtual_height;

	if ((uint32)info.current_mode.h_display_start
			+ info.current_mode.timing.h_display
			> info.current_mode.virtual_width
		|| (uint32)info.current_mode.v_display_start
			+ info.current_mode.timing.v_display
			> info.current_mode.virtual_height) {
		return false;
	}

	uint32 format;
	switch (info.current_mode.space) {
		case B_CMAP8:
			format = DISPLAY_CONTROL_CMAP8;
			break;
		case B_RGB15_LITTLE:
			format = DISPLAY_CONTROL_RGB15;
			break;
		case B_RGB16_LITTLE:
			format = DISPLAY_CONTROL_RGB16;
			break;
		case B_RGB32_LITTLE:
			format = DISPLAY_CONTROL_RGB32;
			break;
		default:
			return false;
	}

	uint32 expectedOffset
		= (uint32)info.current_mode.v_display_start * info.bytes_per_row
			+ (uint32)info.current_mode.h_display_start * bytesPerPixel;
	intel_legacy_scanout_plane planes[3];
	for (uint32 i = 0; i < planeCount; i++) {
		uint32 offset = planeOffsets[i];
		planes[i].control = read32(INTEL_DISPLAY_A_CONTROL + offset);
		planes[i].surface = read32(INTEL_DISPLAY_A_SURFACE + offset);
		planes[i].stride = read32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset);
		// On i965 and newer DSPxBASE aliases DSPxLINOFF for linear
		// scanout. DSPxOFFSET at 0x1a4 is the tiled offset register.
		planes[i].linear_offset = read32(INTEL_DISPLAY_A_BASE + offset);
	}

	if (info.device_type.InGroup(INTEL_GROUP_ILK)
		&& !intel_ironlake_scanout_trickle_feed_is_valid(planes,
			planeCount, DISPLAY_CONTROL_ENABLED, 1UL << 14)) {
		return false;
	}

	return intel_legacy_scanout_is_valid(planes, planeCount,
		DISPLAY_CONTROL_ENABLED, DISPLAY_CONTROL_TILE_MODE_MASK,
		DISPLAY_CONTROL_COLOR_MASK, format, info.frame_buffer_offset,
		info.bytes_per_row, expectedOffset, bytesPerPixel,
		info.current_mode.virtual_width, info.current_mode.virtual_height,
		info.current_mode.h_display_start, info.current_mode.v_display_start,
		info.current_mode.timing.h_display, info.current_mode.timing.v_display,
		surfaceSize);
}

// Broadwell (Gen8) and Skylake through Ice Lake (Gen9-Gen11) use primary
// plane stride in 64-byte units and share the surface/offset/size/position
// register layout. The pixel format encoding changes after Gen8.
// All of these platforms expose the same primary-plane register offsets.
static bool
gen8plus_scanout_is_linear(const intel_shared_info& info,
	uint32 bytesPerPixel)
{
	const uint32 generation = info.device_type.Generation();
	if (generation < 8 || generation > 11 || bytesPerPixel == 0)
		return false;

	if ((uint32)info.current_mode.h_display_start
			+ info.current_mode.timing.h_display
			> info.current_mode.virtual_width
		|| (uint32)info.current_mode.v_display_start
			+ info.current_mode.timing.v_display
			> info.current_mode.virtual_height) {
		return false;
	}

	const bool isGen8 = generation == 8;
	const uint32 surfaceAlignment = isGen8 ? 4 * 1024 : 256 * 1024;
	if ((info.frame_buffer_offset & (surfaceAlignment - 1)) != 0)
		return false;

	const uint32 strideUnit = 64;
	if (info.bytes_per_row == 0 || info.bytes_per_row % strideUnit != 0)
		return false;

	uint32 formatMask;
	uint32 expectedFormat;
	if (isGen8) {
		formatMask = DISPLAY_CONTROL_COLOR_MASK;
		switch (bytesPerPixel) {
			case 1: expectedFormat = DISPLAY_CONTROL_CMAP8; break;
			case 2: expectedFormat = DISPLAY_CONTROL_RGB16; break;
			case 4: expectedFormat = DISPLAY_CONTROL_RGB32; break;
			default: return false;
		}
	} else {
		// ICL expands the field down through bit 23. Existing RGB/C8
		// encodings remain identical when that extension bit is zero.
		formatMask = generation >= 11 ? (0x1fUL << 23)
			: DISPLAY_CONTROL_COLOR_MASK_SKY;
		switch (bytesPerPixel) {
			case 1: expectedFormat = DISPLAY_CONTROL_CMAP8_SKY; break;
			case 2: expectedFormat = DISPLAY_CONTROL_RGB16_SKY; break;
			case 4: expectedFormat = DISPLAY_CONTROL_RGB32_SKY; break;
			default: return false;
		}
	}

	const uint32 expectedStride = info.bytes_per_row / strideUnit;
	const uint32 expectedOffset
		= ((uint32)info.current_mode.v_display_start << 16)
			| (uint32)info.current_mode.h_display_start;
	if (info.current_mode.timing.h_display == 0
		|| info.current_mode.timing.v_display == 0)
		return false;
	const uint32 expectedSize
		= ((uint32)(info.current_mode.timing.v_display - 1) << 16)
			| (uint32)(info.current_mode.timing.h_display - 1);
	const uint32 planeOffsets[] = {
		0, INTEL_PLANE_OFFSET, INTEL_PLANE_OFFSET * 2
	};
	intel_gen8plus_scanout_plane planes[3];
	for (uint32 i = 0; i < 3; i++) {
		const uint32 offset = planeOffsets[i];
		planes[i].control = read32(INTEL_DISPLAY_A_CONTROL + offset);
		planes[i].surface = read32(INTEL_DISPLAY_A_SURFACE + offset);
		planes[i].stride = read32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset);
		planes[i].offset = read32(INTEL_DISPLAY_A_OFFSET_HAS + offset);
		planes[i].size = read32(INTEL_DISPLAY_A_IMAGE_SIZE + offset);
		planes[i].position = read32(INTEL_DISPLAY_A_POS + offset);
	}

	const uint32 rotationMask = 3;
	return intel_gen8plus_scanout_is_valid(planes, 3,
		DISPLAY_CONTROL_ENABLED, DISPLAY_CONTROL_TILE_MODE_MASK,
		rotationMask, formatMask, expectedFormat, info.frame_buffer_offset,
		expectedStride, expectedOffset, expectedSize, 0, bytesPerPixel,
		(uint64)info.bytes_per_row * info.current_mode.virtual_height,
		info.bytes_per_row);
}


// Tiger Lake and Alder Lake use the Gen12 universal-plane register model.
// Validate the live register snapshot before exposing the linear surface to
// CPU writes. Display version is platform-specific: Alder Lake uses display
// version 13 and has a larger stride limit than Tiger Lake display version 12.
static bool
gen12plus_scanout_is_linear(const intel_shared_info& info,
	uint32 bytesPerPixel)
{
	const DeviceType& deviceType = info.device_type;
	// This validated software-engine path currently targets Tiger Lake
	// display version 12 only. Alder Lake display version 13 has a distinct
	// DBUF topology and remains fail-closed pending its own PRM integration.
	if (!deviceType.InFamily(INTEL_FAMILY_LAKE)
		|| !deviceType.InGroup(INTEL_GROUP_TGL)
		|| (info.current_mode.space != B_RGB16_LITTLE
			&& info.current_mode.space != B_RGB32_LITTLE)
		|| bytesPerPixel == 0) {
		return false;
	}

	if ((uint32)info.current_mode.h_display_start
			+ info.current_mode.timing.h_display
			> info.current_mode.virtual_width
		|| (uint32)info.current_mode.v_display_start
			+ info.current_mode.timing.v_display
			> info.current_mode.virtual_height
		|| info.current_mode.timing.h_display == 0
		|| info.current_mode.timing.v_display == 0) {
		return false;
	}

	const uint32 strideUnit = 64;
	if (info.bytes_per_row == 0
		|| (info.bytes_per_row % strideUnit) != 0)
		return false;

	uint32 expectedFormat;
	switch (bytesPerPixel) {
		case 2: expectedFormat = DISPLAY_CONTROL_RGB16_SKY; break;
		case 4: expectedFormat = DISPLAY_CONTROL_RGB32_SKY; break;
		default: return false;
	}

	const uint32 expectedOffset
		= ((uint32)info.current_mode.v_display_start << 16)
			| (uint32)info.current_mode.h_display_start;
	const uint32 expectedSize
		= ((uint32)(info.current_mode.timing.v_display - 1) << 16)
			| (uint32)(info.current_mode.timing.h_display - 1);
	// Gen12 exposes four primary-plane blocks at A/B/C/D offsets.
	const uint32 planeOffsets[] = {
		0, INTEL_PLANE_OFFSET, INTEL_PLANE_OFFSET * 2,
		INTEL_PLANE_OFFSET * 3
	};
	const uint32 maxStride = 32 * 1024;
	const uint64 surfaceSize = (uint64)info.bytes_per_row
		* info.current_mode.virtual_height;
	// Do not expose a CPU-writable scanout if the computed virtual surface
	// extends beyond the mapped graphics aperture.
	if (info.frame_buffer_offset > info.graphics_memory_size
		|| surfaceSize > (uint64)info.graphics_memory_size
			- info.frame_buffer_offset) {
		return false;
	}
	bool foundActivePlane = false;
	const bool isTigerLake = deviceType.InGroup(INTEL_GROUP_TGL);
	if (isTigerLake) {
		if ((read32(INTEL_TGL_NDE_RSTWRN_OPT)
				& INTEL_TGL_PCH_RESET_HANDSHAKE) == 0
			|| !intel_tgl_cdclk_state_is_ready(
				read32(INTEL_TGL_CDCLK_PLL_ENABLE),
				read32(INTEL_TGL_CDCLK_CTL))) {
			return false;
		}

		uint32 pchFuses = read32(INTEL_TGL_PCH_DISPLAY_FUSES);
		uint32 rawClockMask = INTEL_TGL_RAWCLK_INTEGER_MASK
			| INTEL_TGL_RAWCLK_FRACTION_NUM_MASK
			| INTEL_TGL_RAWCLK_FRACTION_DEN_MASK
			| INTEL_TGL_RAWCLK_MHZ_MASK;
		if ((read32(INTEL_TGL_RAWCLK_FREQ) & rawClockMask)
			!= intel_tgl_raw_clock_value(pchFuses)) {
			return false;
		}

		const uint32 comboPhyRegisters[] = {
			INTEL_TGL_PORT_COMP_DW0_A,
			INTEL_TGL_PORT_COMP_DW0_B,
			INTEL_TGL_PORT_COMP_DW0_C
		};
		for (uint32 i = 0; i < 3; i++) {
			if ((read32(comboPhyRegisters[i])
					& INTEL_TGL_PORT_COMP_INITIALIZED) == 0) {
				return false;
			}
		}

		uint32 activePipeMask = 0;
		for (uint32 i = 0; i < 4; i++) {
			if (gInfo->pipes[i] != NULL && gInfo->pipes[i]->IsEnabled())
				activePipeMask |= 1UL << i;
		}
		uint32 requiredPowerWell
			= intel_tgl_required_power_well_for_pipe_mask(activePipeMask);
		if (requiredPowerWell == 0)
			return false;

		const uint32 powerWellStateBits[] = {0, INTEL_TGL_PG1_STATE,
			INTEL_TGL_PG2_STATE, INTEL_TGL_PG3_STATE,
			INTEL_TGL_PG4_STATE, INTEL_TGL_PG5_STATE};
		const uint32 fuseDistributionBits[] = {0,
			INTEL_TGL_PG1_DISTRIBUTION_DONE,
			INTEL_TGL_PG2_DISTRIBUTION_DONE,
			INTEL_TGL_PG3_DISTRIBUTION_DONE,
			INTEL_TGL_PG4_DISTRIBUTION_DONE,
			INTEL_TGL_PG5_DISTRIBUTION_DONE};
		uint32 powerWellControl = read32(INTEL_TGL_PWR_WELL_CTL2);
		uint32 fuseStatus = read32(INTEL_TGL_FUSE_STATUS);
		if ((fuseStatus & INTEL_TGL_PG0_DISTRIBUTION_DONE) == 0)
			return false;
		for (uint32 well = 1; well <= requiredPowerWell; well++) {
			if ((powerWellControl & powerWellStateBits[well]) == 0
				|| (fuseStatus & fuseDistributionBits[well]) == 0) {
				return false;
			}
		}
	}
	// The Gen12 CPU scanout path does not yet reserve a separate cursor
	// DBUF allocation. The cursor is attached to Pipe A in this accelerant;
	// check it only if Pipe A is actually active.
	if (isTigerLake) {
		const uint32 aboxRegisters[] = {
			INTEL_TGL_MBUS_ABOX_CTL,
			INTEL_TGL_MBUS_ABOX1_CTL,
			INTEL_TGL_MBUS_ABOX2_CTL
		};
		const uint32 aboxMask = (1UL << 31) | (3UL << 20)
			| (0x0fUL << 16) | (0x1fUL << 8) | 0x1fUL;
		const uint32 aboxValue = (1UL << 31) | (1UL << 20)
			| (1UL << 16) | (16UL << 8) | 16UL;
		for (uint32 i = 0; i < 3; i++) {
			if ((read32(aboxRegisters[i]) & aboxMask) != aboxValue)
				return false;
		}

		if ((read32(INTEL_TGL_BW_BUDDY1_CTL)
				& INTEL_TGL_BW_BUDDY_DISABLE) == 0
			|| (read32(INTEL_TGL_BW_BUDDY2_CTL)
				& INTEL_TGL_BW_BUDDY_DISABLE) == 0
			|| (read32(INTEL_TGL_BW_BUDDY1_PAGE_MASK) & 0x0fffffff) != 0
			|| (read32(INTEL_TGL_BW_BUDDY2_PAGE_MASK) & 0x0fffffff) != 0) {
			return false;
		}

		uint32 dbufS1 = read32(INTEL_DBUF_CTL_S1);
		uint32 dbufS2 = read32(INTEL_DBUF_CTL_S2);
		uint32 dbufServiceS1 = read32(INTEL_DBUF_CTL2_S1);
		uint32 dbufServiceS2 = read32(INTEL_DBUF_CTL2_S2);
		if ((dbufS1 & (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON))
				!= (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON)
			|| (dbufS2 & (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON))
				!= (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON)
			|| ((dbufS1 >> 19) & 0x1f) != 8
			|| ((dbufS2 >> 19) & 0x1f) != 8
			|| ((dbufServiceS1 >> 8) & 0x1f) == 0
			|| ((dbufServiceS1 >> 4) & 0x0f) == 0
			|| (dbufServiceS1 & 0x0f) == 0
			|| ((dbufServiceS2 >> 8) & 0x1f) == 0
			|| ((dbufServiceS2 >> 4) & 0x0f) == 0
			|| (dbufServiceS2 & 0x0f) == 0) {
			return false;
		}
	}
	for (uint32 i = 0; i < 4; i++) {
		if (gInfo->pipes[i] == NULL || !gInfo->pipes[i]->IsEnabled())
			continue;
		const uint32 offset = planeOffsets[i];
		PanelFitter* fitter = gInfo->pipes[i]->PFT();
		if (fitter != NULL
			&& !fitter->IsScalingWithinLimits(
				info.current_mode.timing.h_display,
				info.current_mode.timing.v_display)) {
			return false;
		}
		const uint32 dboxMask = (1UL << 31) | (3UL << 14)
			| (0x1fUL << 8) | 0x0fUL;
		const uint32 dboxValue = (1UL << 31) | (2UL << 14)
			| (12UL << 8) | 2UL;
		if ((read32(INTEL_TGL_PIPE_MBUS_DBOX_CTL_A + offset) & dboxMask)
			!= dboxValue) {
			return false;
		}
		// The documented basic DBUF profile supports one universal plane
		// and no cursor per pipe. Reject firmware-enabled secondary planes
		// and cursors rather than validating an undersized allocation.
		if ((read32(INTEL_CURSOR_CONTROL + offset)
				& (CURSOR_MODE_MASK_TGL | CURSOR_PIPE_CSC_ENABLE_TGL)) != 0) {
			return false;
		}
		for (uint32 secondary = 1; secondary <= 2; secondary++) {
			if ((read32(INTEL_DISPLAY_A_CONTROL + offset
					+ secondary * 0x100) & DISPLAY_CONTROL_ENABLED) != 0) {
				return false;
			}
		}
		intel_gen12_scanout_plane plane = {};
		plane.control = read32(INTEL_DISPLAY_A_CONTROL + offset);
		if ((plane.control & DISPLAY_CONTROL_ENABLED) == 0)
			continue;

		// Only read the remaining plane and DBUF registers after confirming
		// that this pipe is active; inactive pipes may be power-gated.
		plane.surface = read32(INTEL_DISPLAY_A_SURFACE + offset);
		plane.stride = read32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset);
		plane.offset = read32(INTEL_DISPLAY_A_OFFSET_HAS + offset);
		plane.size = read32(INTEL_DISPLAY_A_IMAGE_SIZE + offset);
		plane.position = read32(INTEL_DISPLAY_A_POS + offset);
		plane.colorControl = read32(INTEL_DISPLAY_A_PLANE_COLOR_CONTROL
			+ offset);
		plane.watermark0 = read32(INTEL_DISPLAY_A_PLANE_WATERMARK_0
			+ offset);
		for (uint32 level = 0; level < 7; level++) {
			plane.watermarkHigh[level] = read32(
				INTEL_DISPLAY_A_PLANE_WATERMARK_0 + offset
					+ (level + 1) * 4);
		}
		plane.bufferConfig = read32(INTEL_DISPLAY_A_PLANE_BUFFER_CONFIG
			+ offset);
		if (plane.bufferConfig != intel_tgl_basic_plane_buffer_config(i))
			return false;
		foundActivePlane = true;
		if (!intel_gen12_scanout_is_valid(plane, DISPLAY_CONTROL_ENABLED,
				DISPLAY_CONTROL_TILE_MODE_MASK, 3,
				(0x1fUL << 23) | (0x7fUL << 16),
				expectedFormat, info.frame_buffer_offset,
				info.bytes_per_row / strideUnit, expectedOffset, expectedSize,
				0, bytesPerPixel, 4096, maxStride, surfaceSize,
				info.bytes_per_row)) {
			return false;
		}
	}


	return foundActivePlane;
}


// Haswell Gen7.5 uses the plane surface plus DSPxOFFSET coordinates rather
// than the Ivy Bridge byte-addressed DSPxLINOFF. Verify the programmed
// surface, stride, offset, and linear tiling mode before allowing CPU access.
static bool
haswell_scanout_is_linear(const intel_shared_info& info)
{
	const uint32 planeOffsets[] = {
		0, INTEL_PLANE_OFFSET, INTEL_PLANE_OFFSET * 2
	};
	const uint32 expectedOffset
		= ((uint32)info.current_mode.v_display_start << 16)
			| (uint32)info.current_mode.h_display_start;
	bool foundActivePlane = false;

	if ((uint32)info.current_mode.h_display_start
			+ info.current_mode.timing.h_display
			> info.current_mode.virtual_width
		|| (uint32)info.current_mode.v_display_start
			+ info.current_mode.timing.v_display
			> info.current_mode.virtual_height) {
		return false;
	}

	for (uint32 i = 0; i < 3; i++) {
		uint32 offset = planeOffsets[i];
		uint32 control = read32(INTEL_DISPLAY_A_CONTROL + offset);
		if ((control & DISPLAY_CONTROL_ENABLED) == 0)
			continue;

		foundActivePlane = true;
		if ((control & DISPLAY_CONTROL_TILE_MODE_MASK) != 0
			|| read32(INTEL_DISPLAY_A_SURFACE + offset)
				!= info.frame_buffer_offset
			|| read32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset)
				!= info.bytes_per_row
			|| read32(INTEL_DISPLAY_A_OFFSET_HAS + offset)
				!= expectedOffset) {
			return false;
		}
	}

	return foundActivePlane;
}


static bool
cpu_framebuffer_is_valid(uint8** _frameBuffer,
	uint32* _bytesPerPixel)
{
	// engine_count() may be called before initialization or while the
	// accelerant is being torn down. Keep the validation helper safe even
	// when no shared-info block is currently published.
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return false;

	intel_shared_info& info = *gInfo->shared_info;
	if (info.graphics_memory == NULL || info.frame_buffer == 0) {
		return false;
	}

	// Only generations with an implemented and readback-validated linear
	// primary-plane layout may expose the framebuffer to CPU raster writes.
	// Gen2-Gen3 still need chipset-specific GTT validation. Iron Lake has
	// a distinct CPU primary-plane validator and a guarded desktop-only path;
	// mobile remains excluded pending VT-d-aware GTT unbind/idle handling.
	// The desktop path is source-enabled but not hardware-qualified; its
	// global SNBT PTE policy still needs confirmation from Intel's SNBT Range
	// chapter or equivalent authoritative documentation.
	// Gen4 is admitted only with a non-reserved GTT allocation, a
	// write-combining aperture, and readback-validated linear scanout.
	// Iron Lake desktop is admitted only with an explicitly uncached CPU
	// aperture and the chipset flush page; mobile Iron Lake remains disabled
	// because its VT-d-dependent GTT unbind/idle workaround is not implemented.
	// Gen8-Gen11 are admitted only through their separate plane validator.
	// Do not let an unknown generation fall through merely because it is
	// newer than Gen6.
	const uint32 generation = info.device_type.Generation();
	// Generation numbers alone are not enough: Cherryview is Gen8-class
	// but does not use the Broadwell display-plane register layout.
	bool gen4Display = generation == 4
		&& (info.device_type.InGroup(INTEL_GROUP_96x)
			|| info.device_type.InGroup(INTEL_GROUP_G4x));
	bool ironLakeDisplay = generation == 5
		&& info.device_type.InGroup(INTEL_GROUP_ILK);
	bool ironLakeDesktop = ironLakeDisplay
		&& info.device_type.IsModel(INTEL_MODEL_ILKG);
	// Gen4 CPU writes require both WC aperture access and the chipset
	// flush-page operation after GTT PTE updates. A GTT readback alone is
	// not equivalent; keep the pair fail-closed if either prerequisite is
	// missing.
	if (gen4Display && !intel_gen4_cpu_aperture_is_valid(
			info.graphics_memory_write_combining,
			info.graphics_memory_gtt_flush_page)) {
		return false;
	}
	bool gen8ThroughGen11
		= (generation == 8
			&& info.device_type.InGroup(INTEL_GROUP_BDW))
		|| (generation >= 9 && generation <= 11
			&& info.device_type.InFamily(INTEL_FAMILY_LAKE));
	bool gen12Plus = generation >= 12
		&& info.device_type.InFamily(INTEL_FAMILY_LAKE)
		&& (info.device_type.InGroup(INTEL_GROUP_TGL)
			|| info.device_type.InGroup(INTEL_GROUP_ALD));
	bool supportedScanout
		= gen4Display
		|| info.device_type.InGroup(INTEL_GROUP_SNB)
		|| info.device_type.InGroup(INTEL_GROUP_IVB)
		|| info.device_type.InGroup(INTEL_GROUP_VLV)
		|| ironLakeDisplay
		|| info.device_type.InGroup(INTEL_GROUP_HAS)
		|| gen8ThroughGen11 || gen12Plus;
	if (!supportedScanout)
		return false;

	// Iron Lake's CPU display engine uses the same surface, stride, and
	// linear-offset register layout, but has its own mandatory trickle-feed
	// control bit. Scanout validation is separate from the aperture policy;
	// the desktop path below requires an explicitly uncached CPU mapping.
	if (ironLakeDisplay
		&& !gen4plus_scanout_is_linear(info,
			(info.bits_per_pixel == 15 ? 2 : info.bits_per_pixel / 8),
			false)) {
		return false;
	}
	// Linux i915 only disables WC for Iron Lake when VT-d maps the GPU;
	// the driver cannot query that state here. Use an uncached CPU aperture
	// and restrict initial enablement to desktop Iron Lake, for which the
	// mobile-specific idle-before-unbind workaround does not apply. The
	// mobile path remains fail-closed until Haiku can detect VT-d and idle
	// the GPU before every affected GTT unbind.
	if (ironLakeDisplay
		&& !intel_ironlake_cpu_aperture_is_valid(ironLakeDesktop,
			info.graphics_memory_uncached,
			info.graphics_memory_gtt_flush_page)) {
		return false;
	}

	// Gen4+ primary planes use DSPSURF plus DSPLINOFF for linear
	// scanout. This includes Sandy Bridge, Ivy Bridge, and ValleyView; Haswell uses
	// DSPSURF plus DSPOFFSET and is validated separately below.
	if ((info.device_type.InGroup(INTEL_GROUP_SNB)
			|| info.device_type.InGroup(INTEL_GROUP_IVB)
			|| info.device_type.InGroup(INTEL_GROUP_VLV))
		&& !gen4plus_scanout_is_linear(info,
			(info.bits_per_pixel == 15 ? 2 : info.bits_per_pixel / 8),
			!info.device_type.InGroup(INTEL_GROUP_SNB)
				&& !info.device_type.InGroup(INTEL_GROUP_VLV))) {
		return false;
	}

	uint32 bitsPerPixel = info.bits_per_pixel;
	if (bitsPerPixel == 15)
		bitsPerPixel = 16;
	if (bitsPerPixel != 8 && bitsPerPixel != 16 && bitsPerPixel != 32)
		return false;

	uint32 bytesPerPixel = bitsPerPixel / 8;
	if (gen4Display
		&& !gen4plus_scanout_is_linear(info, bytesPerPixel, false)) {
		return false;
	}
	if (info.device_type.InGroup(INTEL_GROUP_HAS)
		&& !haswell_scanout_is_linear(info)) {
		return false;
	}
	if (gen8ThroughGen11
		&& !gen8plus_scanout_is_linear(info, bytesPerPixel)) {
		return false;
	}
	if (gen12Plus
		&& !gen12plus_scanout_is_linear(info, bytesPerPixel)) {
		return false;
	}

	if (((addr_t)info.frame_buffer & (bytesPerPixel - 1)) != 0)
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
	if (!haswell_cpu_surface_is_valid(surface))
		return false;

	// Iron Lake desktop uses an explicitly uncached mapping to avoid stale
	// CPU cache lines on the non-snooped GTT path. Other admitted generations
	// retain the WC requirement; Gen4's WC + flush-page pair was checked above.
	if (ironLakeDesktop && !info.graphics_memory_uncached)
		return false;
	if (!gen4Display && !ironLakeDesktop
			&& !info.graphics_memory_write_combining) {
		return false;
	}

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
	if (!cpu_framebuffer_is_valid(&frameBuffer, &bytesPerPixel))
		return;

	(void)haswell_cpu_blit_rect(current_haswell_blt_surface(), frameBuffer,
		bytesPerPixel, params.src_left, params.src_top, params.dest_left,
		params.dest_top, params.width, params.height);
}


static void
cpu_fill(const fill_rect_params& rect, uint32 color, bool invert)
{
	uint8* frameBuffer;
	uint32 bytesPerPixel;
	if (!cpu_framebuffer_is_valid(&frameBuffer, &bytesPerPixel))
		return;

	(void)haswell_cpu_fill_rect(current_haswell_blt_surface(), frameBuffer,
		bytesPerPixel, rect.left, rect.top, rect.right, rect.bottom, color,
		invert);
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



// All 2D engine hooks are implemented with the validated CPU raster path.
// There are intentionally no GPU BLT packets, render-ring submissions, or
// BCS submissions in this accelerant.

void
intel_screen_to_screen_blit(engine_token* token, blit_params* params,
	uint32 count)
{
	// Drawing hooks may only use the framebuffer while holding our engine
	// token. Reject stale, foreign, or null tokens before touching scanout.
	if (token != &sEngineToken || params == NULL || count == 0)
		return;

	for (uint32 i = 0; i < count; i++)
		cpu_blit(params[i]);
}


void
intel_fill_rectangle(engine_token* token, uint32 color,
	fill_rect_params* params, uint32 count)
{
	if (token != &sEngineToken || params == NULL || count == 0)
		return;

	for (uint32 i = 0; i < count; i++)
		cpu_fill(params[i], color, false);
}


void
intel_invert_rectangle(engine_token* token, fill_rect_params* params,
	uint32 count)
{
	if (token != &sEngineToken || params == NULL || count == 0)
		return;

	for (uint32 i = 0; i < count; i++)
		cpu_fill(params[i], 0, true);
}


void
intel_fill_span(engine_token* token, uint32 color, uint16* _params,
	uint32 count)
{
	if (token != &sEngineToken)
		return;

	struct span_params {
		uint16	top;
		uint16	left;
		uint16	right;
	} *params = (struct span_params*)_params;

	if (params == NULL || count == 0)
		return;

	for (uint32 i = 0; i < count; i++)
		cpu_fill_span(params[i].top, params[i].left, params[i].right,
			color);
}
