/*
 * Copyright 2006-2010, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Support for i915 chipset and up based on the X driver,
 * Copyright 2006-2007 Intel Corporation.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <Debug.h>

#include <create_display_modes.h>
#include <ddc.h>
#include <edid.h>
#include <validate_display_mode.h>

#include "accelerant_protos.h"
#include "accelerant.h"
#include "pll.h"
#include "Ports.h"
#include "utility.h"
#include "intel_backlight_pwm.h"


#undef TRACE
#define TRACE_MODE
#ifdef TRACE_MODE
#	define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#	define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


static void
get_color_space_format(const display_mode &mode, uint32 &colorMode,
	uint32 &bytesPerRow, uint32 &bitsPerPixel)
{
	uint32 bytesPerPixel;

	switch (mode.space) {
		case B_RGB32_LITTLE:
			if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
				colorMode = DISPLAY_CONTROL_RGB32_SKY;
			} else {
				colorMode = DISPLAY_CONTROL_RGB32;
			}
			bytesPerPixel = 4;
			bitsPerPixel = 32;
			break;
		case B_RGB16_LITTLE:
			if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
				colorMode = DISPLAY_CONTROL_RGB16_SKY;
			} else {
				colorMode = DISPLAY_CONTROL_RGB16;
			}
			bytesPerPixel = 2;
			bitsPerPixel = 16;
			break;
		case B_RGB15_LITTLE:
			if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
				colorMode = DISPLAY_CONTROL_RGB15_SKY;
			} else {
				colorMode = DISPLAY_CONTROL_RGB15;
			}
			bytesPerPixel = 2;
			bitsPerPixel = 15;
			break;
		case B_CMAP8:
		default:
			if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
				colorMode = DISPLAY_CONTROL_CMAP8_SKY;
			} else {
				colorMode = DISPLAY_CONTROL_CMAP8;
			}
			bytesPerPixel = 1;
			bitsPerPixel = 8;
			break;
	}

	bytesPerRow = mode.virtual_width * bytesPerPixel;

	// Make sure bytesPerRow is a multiple of 64
	if ((bytesPerRow & 63) != 0)
		bytesPerRow = (bytesPerRow + 63) & ~63;
}


static bool
sanitize_display_mode(display_mode& mode)
{
	uint16 pixelCount = 1;
	// Older cards require pixel count to be even
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_Gxx)
			|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_96x)
			|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_94x)
			|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_91x)
			|| gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_8xx)) {
		pixelCount = 2;
	}

	display_constraints constraints = {
		// resolution
		320, 4096, 200, 4096,
		// pixel clock
		gInfo->shared_info->pll_info.min_frequency,
		gInfo->shared_info->pll_info.max_frequency,
		// horizontal
		{pixelCount, 0, 8160, 32, 8192, 0, 8192},
		{1, 1, 8190, 2, 8192, 1, 8192}
	};

	return sanitize_display_mode(mode, constraints,
		gInfo->has_edid ? &gInfo->edid_info : NULL);
}


// #pragma mark -


static status_t
set_frame_buffer_registers(uint32 offset)
{
	intel_shared_info &sharedInfo = *gInfo->shared_info;
	display_mode &mode = sharedInfo.current_mode;
	uint32 bytes_per_pixel = (sharedInfo.bits_per_pixel + 7) / 8;

	if (sharedInfo.device_type.InGroup(INTEL_GROUP_96x)
		|| sharedInfo.device_type.InGroup(INTEL_GROUP_G4x)
		|| sharedInfo.device_type.InGroup(INTEL_GROUP_ILK)
		|| sharedInfo.device_type.InFamily(INTEL_FAMILY_SER5)
		|| sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE)
		|| sharedInfo.device_type.InFamily(INTEL_FAMILY_SOC0)) {
		const uint32 generation = sharedInfo.device_type.Generation();
		const bool gen8PlusPlaneLayout
			= (generation == 8
				&& sharedInfo.device_type.InGroup(INTEL_GROUP_BDW))
			|| (generation >= 9 && generation <= 11
				&& sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE));
		if (gen8PlusPlaneLayout) {
			// Broadwell PRI_STRIDE stores the byte stride in bits 15:6;
			// Skylake and newer express it as 64-byte cache-line units.
			const uint32 strideUnit = 64;
			if (mode.timing.h_display == 0
				|| mode.timing.v_display == 0
				|| sharedInfo.bytes_per_row == 0
				|| sharedInfo.bytes_per_row % strideUnit != 0) {
				ERROR("%s: invalid Gen8+ primary plane dimensions or stride "
					"(%" B_PRIu16 "x%" B_PRIu16 ", %" B_PRIu32 " bytes)\n",
					__func__, mode.timing.h_display, mode.timing.v_display,
					sharedInfo.bytes_per_row);
				return B_BAD_VALUE;
			}
			// Validate the complete register payload before touching any plane
			// state. The subsequent PLANE_SURF write arms the update.
			write32(INTEL_DISPLAY_A_POS + offset, 0);
			write32(INTEL_DISPLAY_A_IMAGE_SIZE + offset,
				((uint32)(mode.timing.v_display - 1) << 16)
					| (uint32)(mode.timing.h_display - 1));
			write32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset,
				sharedInfo.bytes_per_row / strideUnit);
			read32(INTEL_DISPLAY_A_BYTES_PER_ROW + offset);
		}
		if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)
			|| sharedInfo.device_type.InGroup(INTEL_GROUP_BDW)
			|| (generation >= 9 && generation <= 11
			&& sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE))) {
			// Haswell through Ice Lake use the plane's X/Y offset register.
			// On Gen9+ the legacy base register address is reserved; writing
			// the byte offset there does not configure PLANE_OFFSET.
			write32(INTEL_DISPLAY_A_OFFSET_HAS + offset,
				((uint32)mode.v_display_start << 16)
					| (uint32)mode.h_display_start);
			read32(INTEL_DISPLAY_A_OFFSET_HAS + offset);
		} else {
			write32(INTEL_DISPLAY_A_BASE + offset,
				mode.v_display_start * sharedInfo.bytes_per_row
				+ mode.h_display_start * bytes_per_pixel);
			read32(INTEL_DISPLAY_A_BASE + offset);
		}
		write32(INTEL_DISPLAY_A_SURFACE + offset, sharedInfo.frame_buffer_offset);
		read32(INTEL_DISPLAY_A_SURFACE + offset);
	} else {
		write32(INTEL_DISPLAY_A_BASE + offset, sharedInfo.frame_buffer_offset
			+ mode.v_display_start * sharedInfo.bytes_per_row
			+ mode.h_display_start * bytes_per_pixel);
		read32(INTEL_DISPLAY_A_BASE + offset);
	}

	return B_OK;
}


status_t
set_frame_buffer_base()
{
	// TODO we always set both displays to the same address. When we support
	// multiple framebuffers, they should get different addresses here.
	status_t status = set_frame_buffer_registers(0);
	if (status != B_OK)
		return status;

	status = set_frame_buffer_registers(INTEL_DISPLAY_OFFSET);
	if (status != B_OK)
		return status;

	uint32 generation = gInfo->shared_info->device_type.Generation();
	bool hasGen8PlusPlaneLayout
		= (generation == 8
			&& gInfo->shared_info->device_type.InGroup(INTEL_GROUP_BDW))
		|| (generation >= 9 && generation <= 11
			&& gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE));
	if (hasGen8PlusPlaneLayout) {
		status = set_frame_buffer_registers(INTEL_DISPLAY_OFFSET * 2);
		if (status != B_OK)
			return status;
	}

	return B_OK;
}


static bool
limit_modes_for_gen3_lvds(display_mode* mode)
{
	// Filter out modes with resolution higher than the internal LCD can
	// display.
	// FIXME do this only for that display. The whole display mode logic
	// needs to be adjusted to know which display we're talking about.
	if (gInfo->shared_info->panel_timing.h_display < mode->timing.h_display)
		return false;
	if (gInfo->shared_info->panel_timing.v_display < mode->timing.v_display)
		return false;

	return true;
}

/*!	Creates the initial mode list of the primary accelerant.
	It's called from intel_init_accelerant().
*/
status_t
create_mode_list(void)
{
	CALLED();

	for (uint32 i = 0; i < gInfo->port_count; i++) {
		if (gInfo->ports[i] == NULL)
			continue;

		status_t status = gInfo->ports[i]->GetEDID(&gInfo->edid_info);
		if (status == B_OK) {
			gInfo->has_edid = true;
			break;
		}
	}
	// use EDID found at boot time if there since we don't have any ourselves
	if (!gInfo->has_edid && gInfo->shared_info->has_vesa_edid_info) {
		TRACE("%s: Using VESA edid info\n", __func__);
		memcpy(&gInfo->edid_info, &gInfo->shared_info->vesa_edid_info,
			sizeof(edid1_info));
		// show in log what we got
		edid_dump(&gInfo->edid_info);
		gInfo->has_edid = true;
	}

	display_mode* list;
	uint32 count = 0;

	const color_space kSupportedSpaces[] = {B_RGB32_LITTLE, B_RGB16_LITTLE,
		B_CMAP8};
	const color_space* supportedSpaces;
	int colorSpaceCount;

	if (gInfo->shared_info->device_type.Generation() >= 4) {
		// No B_RGB15, use our custom colorspace list
		supportedSpaces = kSupportedSpaces;
		colorSpaceCount = B_COUNT_OF(kSupportedSpaces);
	} else {
		supportedSpaces = NULL;
		colorSpaceCount = 0;
	}

	// If no EDID, but have vbt from driver, use that mode
	if (!gInfo->has_edid && gInfo->shared_info->got_vbt) {
		// We could not read any EDID info. Fallback to creating a list with
		// only the mode set up by the BIOS.

		check_display_mode_hook limitModes = NULL;
		if (gInfo->shared_info->device_type.Generation() < 4)
			limitModes = limit_modes_for_gen3_lvds;

		display_mode mode;
		mode.timing = gInfo->shared_info->panel_timing;
		mode.space = B_RGB32;
		mode.virtual_width = mode.timing.h_display;
		mode.virtual_height = mode.timing.v_display;
		mode.h_display_start = 0;
		mode.v_display_start = 0;
		mode.flags = 0;

		// TODO: support lower modes via scaling and windowing
		gInfo->mode_list_area = create_display_modes("intel extreme modes", NULL, &mode, 1,
			supportedSpaces, colorSpaceCount, limitModes, &list, &count);
	} else {
		// Otherwise return the 'real' list of modes
		gInfo->mode_list_area = create_display_modes("intel extreme modes",
			gInfo->has_edid ? &gInfo->edid_info : NULL, NULL, 0,
			supportedSpaces, colorSpaceCount, NULL, &list, &count);
	}

	if (gInfo->mode_list_area < B_OK)
		return gInfo->mode_list_area;

	gInfo->mode_list = list;
	gInfo->shared_info->mode_list_area = gInfo->mode_list_area;
	gInfo->shared_info->mode_count = count;

	return B_OK;
}


status_t
wait_for_vblank(void)
{
	return acquire_sem_etc(gInfo->shared_info->vblank_sem, 1, B_RELATIVE_TIMEOUT,
		21000);
		// With the output turned off via DPMS, we might not get any interrupts
		// anymore that's why we don't wait forever for it. At 50Hz, we're sure
		// to get a vblank in at most 20ms, so there is no need to wait longer
		// than that.
}


status_t
wait_for_pipe_vblank(pipe_index pipe)
{
	if (pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return B_BAD_VALUE;

	sem_id sem = gInfo->shared_info->haswell_pipe_vblank_sem[
		pipe - INTEL_PIPE_A];
	if (sem < B_OK)
		return B_NO_INIT;

	// Allow low-refresh modes (down to 10 Hz) while keeping a bounded
	// timeout for DPMS-off and lost-interrupt cases.
	return acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, 100000);
}

/*
 * Gen8+ plane surface updates latch at vertical blank. A register readback
 * only drains the MMIO write; it does not prove that scanout has switched
 * away from the previous surface. Wait for each distinct connected pipe
 * before allowing the previous framebuffer allocation to be recycled.
 */
static status_t
wait_for_active_pipe_surface_latches(uint32 expectedSurfaceOffset)
{
	const uint32 expected = expectedSurfaceOffset & 0xfffff000;

	// Check the actual primary-plane enable state rather than relying on
	// connector detection. Firmware can leave a pipe scanning even when no
	// connected Port object was discovered.
	for (uint32 slot = 0; slot < 3; slot++) {
		uint32 controlRegister = INTEL_DISPLAY_A_CONTROL
			+ slot * INTEL_DISPLAY_OFFSET;
		if ((read32(controlRegister) & DISPLAY_CONTROL_ENABLED) == 0)
			continue;

		// PLANE_SURFLIVE reports the base address currently consumed by
		// scanout. A vblank interrupt marks the start of the update window,
		// but Intel documents that the new active values may not take effect
		// until several active lines have elapsed. Confirm the live address
		// itself before the old allocation can be retired.
		uint32 liveRegister = INTEL_DISPLAY_A_SURFACE_LIVE
			+ slot * INTEL_DISPLAY_OFFSET;
		if ((read32(liveRegister) & 0xfffff000) != expected) {
			// The interrupt is a latency optimization, not the source of
			// truth. DPMS transitions, shared-IRQ delivery failures, or an
			// unavailable per-pipe semaphore must not prevent us from
			// observing a surface that has in fact latched. Conversely, a
			// vblank event alone is never sufficient to retire the old
			// allocation.
			status_t vblankStatus = wait_for_pipe_vblank(
				(pipe_index)(INTEL_PIPE_A + slot));

			bool surfaceLatched = false;
			// Poll the read-only live register for up to 250 ms. This also
			// covers low-refresh modes and the case where the interrupt
			// semaphore was not initialized or the interrupt was lost.
			for (uint32 attempt = 0; attempt < 5000; attempt++) {
				if ((read32(liveRegister) & 0xfffff000) == expected) {
					surfaceLatched = true;
					break;
				}
				spin(50);
			}
			if (!surfaceLatched) {
				if (vblankStatus != B_OK)
					return vblankStatus;
				return B_TIMED_OUT;
			}
		}
	}

	return B_OK;
}


//	#pragma mark -


uint32
intel_accelerant_mode_count(void)
{
	CALLED();
	return gInfo->shared_info->mode_count;
}


status_t
intel_get_mode_list(display_mode* modeList)
{
	CALLED();
	memcpy(modeList, gInfo->mode_list,
		gInfo->shared_info->mode_count * sizeof(display_mode));
	return B_OK;
}


status_t
intel_propose_display_mode(display_mode* target, const display_mode* low,
	const display_mode* high)
{
	CALLED();

	display_mode mode = *target;

	if (sanitize_display_mode(*target)) {
		TRACE("Video mode was adjusted by sanitize_display_mode\n");
		TRACE("Initial mode: Hd %d Hs %d He %d Ht %d Vd %d Vs %d Ve %d Vt %d\n",
			mode.timing.h_display, mode.timing.h_sync_start,
			mode.timing.h_sync_end, mode.timing.h_total,
			mode.timing.v_display, mode.timing.v_sync_start,
			mode.timing.v_sync_end, mode.timing.v_total);
		TRACE("Sanitized: Hd %d Hs %d He %d Ht %d Vd %d Vs %d Ve %d Vt %d\n",
			target->timing.h_display, target->timing.h_sync_start,
			target->timing.h_sync_end, target->timing.h_total,
			target->timing.v_display, target->timing.v_sync_start,
			target->timing.v_sync_end, target->timing.v_total);
	}
	// (most) modeflags are outputs from us (the driver). So we should
	// set them depending on the mode and the current hardware config
	target->flags |= B_SCROLL;

	return is_display_mode_within_bounds(*target, *low, *high)
		? B_OK : B_BAD_VALUE;
}


static void
restore_cursor_after_failed_modeset()
{
	if (gInfo != NULL && gInfo->shared_info != NULL
		&& gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		status_t status = intel_haswell_cursor_restore();
		if (status != B_OK) {
			ERROR("%s: Unable to restore Haswell cursor after failed modeset (%"
				B_PRId32 ")\n", __func__, status);
		}
	}
}


status_t
intel_set_display_mode(display_mode* mode)
{
	if (mode == NULL)
		return B_BAD_VALUE;

	// Apollo Lake/Broxton uses per-port DDI PLLs and PHY sequencing. The
	// generic Port::SetDisplayMode() path below still computes and programs
	// legacy pipe DPLLs; allowing APL through it can select an invalid clock
	// configuration. Keep modesetting disabled until the BXT port-PLL,
	// DDI-PHY, and link-training path is implemented.
	if (gInfo != NULL && gInfo->shared_info != NULL
		&& gInfo->shared_info->pch_info == INTEL_PCH_APL) {
		ERROR("%s: Apollo Lake modesetting is not supported by the legacy "
			"PLL path\n", __func__);
		return B_NOT_SUPPORTED;
	}

	TRACE("%s(%" B_PRIu16 "x%" B_PRIu16 ", virtual: %" B_PRIu16 "x%" B_PRIu16 ")\n", __func__,
		mode->timing.h_display, mode->timing.v_display, mode->virtual_width, mode->virtual_height);

	display_mode target = *mode;

	status_t proposeStatus = intel_propose_display_mode(&target, &target, &target);
	if (proposeStatus != B_OK)
		return proposeStatus;

	uint32 colorMode, bytesPerRow, bitsPerPixel;
	get_color_space_format(target, colorMode, bytesPerRow, bitsPerPixel);

	// TODO: do not go further if the mode is identical to the current one.
	// This would avoid the screen being off when switching workspaces when they
	// have the same resolution.

	intel_shared_info &sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);

	// A pipe-qualified extension plane is independently owned from the
	// legacy sprite. Do not change pipe routing or disable a pipe while any
	// such plane is active, transitional, or pinned. The check is under the
	// same accelerant_lock as all per-pipe lifecycle operations.
	if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)) {
		status_t pipeOverlayStatus
			= intel_haswell_sprite_check_pipe_modeset_locked();
		if (pipeOverlayStatus != B_OK)
			return pipeOverlayStatus;
	}

	// Retire the Haswell cursor and sprite before DPMS or framebuffer
	// changes. Both surfaces are retained if a vblank latch cannot be
	// confirmed, so the display engine never scans freed storage.
	if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)) {
		status_t cursorStatus = intel_haswell_cursor_retire();
		if (cursorStatus != B_OK)
			return cursorStatus;

		status_t spriteStatus = intel_haswell_sprite_retire();
		if (spriteStatus != B_OK) {
			restore_cursor_after_failed_modeset();
			return spriteStatus;
		}
	}

	// Every generation uses the synchronous CPU 2D engine. Serialize every
	// framebuffer transition against CPU raster callbacks before replacing
	// the shared surface metadata. SFENCE drains write-combining stores.
	// The old framebuffer is freed only after dropping engine_lock because
	// the kernel free ioctl acquires that lock itself.
	bool engineLockHeld = false;
	status_t lockStatus = acquire_lock(&sharedInfo.engine_lock);
	if (lockStatus != B_OK) {
		restore_cursor_after_failed_modeset();
		return lockStatus;
	}
	engineLockHeld = true;

	status_t idleStatus = intel_wait_engine_idle_status();
	if (idleStatus != B_OK) {
		release_lock(&sharedInfo.engine_lock);
		engineLockHeld = false;
		restore_cursor_after_failed_modeset();
		return idleStatus;
	}

	// First register dump
	//dump_registers();

	// TODO: This may not be neccesary
	set_display_power_mode(B_DPMS_OFF);

	// Allocate and validate the replacement before releasing the current
	// framebuffer. This preserves the old allocation if allocation or
	// aperture validation fails.
	uint64 frameBufferSize = (uint64)bytesPerRow * target.virtual_height;
	if (bytesPerRow == 0 || target.virtual_height == 0
		|| frameBufferSize > UINT32_MAX
		|| sharedInfo.graphics_memory == NULL
		|| sharedInfo.graphics_memory_size == 0) {
		ERROR("%s: Invalid framebuffer dimensions or aperture\n", __func__);
		if (engineLockHeld)
			release_lock(&sharedInfo.engine_lock);
		restore_cursor_after_failed_modeset();
		set_display_power_mode(sharedInfo.dpms_mode);
		return B_BAD_VALUE;
	}

	addr_t base;
	uint32 framebufferAlignment = 0;
	if (sharedInfo.device_type.Generation() == 8)
		framebufferAlignment = 4 * 1024;
	else if (sharedInfo.device_type.Generation() >= 9
		&& sharedInfo.device_type.Generation() <= 11) {
		// Skylake through Ice Lake require 256 KiB alignment for linear
		// primary-plane surfaces. Pass this to GART allocation rather than
		// hoping the allocator's page alignment happens to satisfy it.
		framebufferAlignment = 256 * 1024;
	}
	status_t allocationStatus = intel_allocate_memory(
		(size_t)frameBufferSize, 0, base, framebufferAlignment);
	if (allocationStatus != B_OK) {
		ERROR("%s: Failed to allocate framebuffer (%" B_PRId32 ")\n",
			__func__, allocationStatus);
		if (engineLockHeld)
			release_lock(&sharedInfo.engine_lock);
		restore_cursor_after_failed_modeset();
		set_display_power_mode(sharedInfo.dpms_mode);
		return allocationStatus;
	}

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	uint64 apertureOffset = base >= apertureBase
		? (uint64)(base - apertureBase) : ~(uint64)0;
	if (apertureOffset > sharedInfo.graphics_memory_size
		|| frameBufferSize > sharedInfo.graphics_memory_size - apertureOffset
		|| apertureOffset > UINT32_MAX) {
		if (engineLockHeld)
			release_lock(&sharedInfo.engine_lock);
		status_t freeStatus = intel_free_memory_checked(base);
		if (freeStatus != B_OK)
			ERROR("%s: Failed to free invalid framebuffer allocation (%"
				B_PRId32 ")\n", __func__, freeStatus);
		ERROR("%s: Framebuffer allocation is outside the graphics aperture\n",
			__func__);
		restore_cursor_after_failed_modeset();
		set_display_power_mode(sharedInfo.dpms_mode);
		return B_BAD_DATA;
	}

	// Clear the new allocation before publishing it to the display engine.
	memset((uint8*)base, 0, (size_t)frameBufferSize);
	// The framebuffer mapping may be write-combining on any Intel
	// generation. Ensure the initial CPU clear reaches memory before a
	// primary plane is allowed to fetch the replacement surface.
	asm volatile("sfence" ::: "memory");

	addr_t oldFrameBuffer = sharedInfo.frame_buffer;
	uint32 oldFrameBufferOffset = sharedInfo.frame_buffer_offset;
	display_mode oldMode = sharedInfo.current_mode;
	uint32 oldBytesPerRow = sharedInfo.bytes_per_row;
	uint32 oldBitsPerPixel = sharedInfo.bits_per_pixel;
	uint32 oldColorMode = 0;
	uint32 oldModeBytesPerRow = 0;
	uint32 oldModeBitsPerPixel = 0;
	get_color_space_format(oldMode, oldColorMode, oldModeBytesPerRow,
		oldModeBitsPerPixel);
	if (oldBytesPerRow == 0)
		oldBytesPerRow = oldModeBytesPerRow;
	if (oldBitsPerPixel == 0)
		oldBitsPerPixel = oldModeBitsPerPixel;

	sharedInfo.frame_buffer = base;
	sharedInfo.frame_buffer_offset = (uint32)apertureOffset;

#if 0
	if ((gInfo->head_mode & HEAD_MODE_TESTING) != 0) {
		// 1. Enable panel power as needed to retrieve panel configuration
		// (use AUX VDD enable bit)
			// skip, did detection already, might need that before that though

		// 2. Enable PCH clock reference source and PCH SSC modulator,
		// wait for warmup (Can be done anytime before enabling port)
			// skip, most certainly already set up by bios to use other ports,
			// will need for coldstart though

		// 3. If enabling CPU embedded DisplayPort A: (Can be done anytime
		// before enabling CPU pipe or port)
		//	a.	Enable PCH 120MHz clock source output to CPU, wait for DMI
		//		latency
		//	b.	Configure and enable CPU DisplayPort PLL in the DisplayPort A
		//		register, wait for warmup
			// skip, not doing eDP right now, should go into
			// EmbeddedDisplayPort class though

		// 4. If enabling port on PCH: (Must be done before enabling CPU pipe
		// or FDI)
		//	a.	Enable PCH FDI Receiver PLL, wait for warmup plus DMI latency
		//	b.	Switch from Rawclk to PCDclk in FDI Receiver (FDI A OR FDI B)
		//	c.	[DevSNB] Enable CPU FDI Transmitter PLL, wait for warmup
		//	d.	[DevILK] CPU FDI PLL is always on and does not need to be
		//		enabled
		FDILink* link = pipe->FDILink();
		if (link != NULL) {
			link->Receiver().EnablePLL();
			link->Receiver().SwitchClock(true);
			link->Transmitter().EnablePLL();
		}

		// 5. Enable CPU panel fitter if needed for hires, required for VGA
		// (Can be done anytime before enabling CPU pipe)
		PanelFitter* fitter = pipe->PanelFitter();
		if (fitter != NULL)
			fitter->Enable(mode);

		// 6. Configure CPU pipe timings, M/N/TU, and other pipe settings
		// (Can be done anytime before enabling CPU pipe)
		pll_divisors divisors;
		compute_pll_divisors(target, divisors, false);
		pipe->ConfigureTimings(divisors);

		// 7. Enable CPU pipe
		pipe->Enable();

8. Configure and enable CPU planes (VGA or hires)
9. If enabling port on PCH:
		//	a.   Program PCH FDI Receiver TU size same as Transmitter TU size for TU error checking
		//	b.   Train FDI
		//		i. Set pre-emphasis and voltage (iterate if training steps fail)
                    ii. Enable CPU FDI Transmitter and PCH FDI Receiver with Training Pattern 1 enabled.
                   iii. Wait for FDI training pattern 1 time
                   iv. Read PCH FDI Receiver ISR ([DevIBX-B+] IIR) for bit lock in bit 8 (retry at least once if no lock)
                    v. Enable training pattern 2 on CPU FDI Transmitter and PCH FDI Receiver
                   vi.  Wait for FDI training pattern 2 time
                  vii. Read PCH FDI Receiver ISR ([DevIBX-B+] IIR) for symbol lock in bit 9 (retry at least once if no
                        lock)
                  viii. Enable normal pixel output on CPU FDI Transmitter and PCH FDI Receiver
                   ix.  Wait for FDI idle pattern time for link to become active
         c.   Configure and enable PCH DPLL, wait for PCH DPLL warmup (Can be done anytime before enabling
              PCH transcoder)
         d.   [DevCPT] Configure DPLL SEL to set the DPLL to transcoder mapping and enable DPLL to the
              transcoder.
         e.   [DevCPT] Configure DPLL_CTL DPLL_HDMI_multipler.
         f.   Configure PCH transcoder timings, M/N/TU, and other transcoder settings (should match CPU settings).
         g.   [DevCPT] Configure and enable Transcoder DisplayPort Control if DisplayPort will be used
         h.   Enable PCH transcoder
10. Enable ports (DisplayPort must enable in training pattern 1)
11. Enable panel power through panel power sequencing
12. Wait for panel power sequencing to reach enabled steady state
13. Disable panel power override
14. If DisplayPort, complete link training
15. Enable panel backlight
	}
#endif

	// make sure VGA display is disabled
	write32(INTEL_VGA_DISPLAY_CONTROL, VGA_DISPLAY_DISABLED);
	read32(INTEL_VGA_DISPLAY_CONTROL);

	// Program every connected output. A partial success is not a successful
	// modeset: remember the first error and restore the previous configuration
	// before releasing either framebuffer.
	status_t modeStatus = B_OK;
	uint32 programmedPortCount = 0;
	for (uint32 i = 0; i < gInfo->port_count; i++) {
		if (gInfo->ports[i] == NULL || !gInfo->ports[i]->IsConnected())
			continue;

		status_t status = gInfo->ports[i]->SetDisplayMode(&target, colorMode);
		if (status != B_OK) {
			ERROR("%s: Port %s failed to set mode (%" B_PRId32 ")\n",
				__func__, gInfo->ports[i]->PortName(), status);
			modeStatus = status;
			break;
		}
		programmedPortCount++;
	}
	if (modeStatus == B_OK && programmedPortCount == 0) {
		ERROR("%s: No connected output accepted the requested mode\n", __func__);
		modeStatus = B_NO_INIT;
	}

	if (modeStatus != B_OK) {
		bool rollbackSucceeded = oldFrameBuffer != 0
			&& oldMode.timing.h_display != 0 && oldMode.timing.v_display != 0;

		if (rollbackSucceeded) {
			sharedInfo.frame_buffer = oldFrameBuffer;
			sharedInfo.frame_buffer_offset = oldFrameBufferOffset;
			sharedInfo.current_mode = oldMode;
			sharedInfo.bytes_per_row = oldBytesPerRow;
			sharedInfo.bits_per_pixel = oldBitsPerPixel;

			for (uint32 i = 0; i < gInfo->port_count; i++) {
				if (gInfo->ports[i] == NULL || !gInfo->ports[i]->IsConnected())
					continue;
				status_t rollbackStatus = gInfo->ports[i]->SetDisplayMode(
					&oldMode, oldColorMode);
				if (rollbackStatus != B_OK) {
					ERROR("%s: Failed to restore port %s (%" B_PRId32 ")\n",
						__func__, gInfo->ports[i]->PortName(), rollbackStatus);
					rollbackSucceeded = false;
				}
			}

			program_pipe_color_modes(oldColorMode);
			status_t framebufferStatus = set_frame_buffer_base();
			if (framebufferStatus != B_OK) {
				ERROR("%s: Failed to restore framebuffer registers (%"
					B_PRId32 ")\n", __func__, framebufferStatus);
				rollbackSucceeded = false;
			}

			if (rollbackSucceeded && sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)) {
				status_t cursorStatus = intel_haswell_cursor_restore();
				if (cursorStatus != B_OK) {
					ERROR("%s: Cursor restore failed during modeset rollback (%"
						B_PRId32 ")\n", __func__, cursorStatus);
					rollbackSucceeded = false;
				}
			}
		}

		if (rollbackSucceeded) {
			set_display_power_mode(sharedInfo.dpms_mode);
			if (sharedInfo.device_type.Generation() >= 8
				&& sharedInfo.device_type.Generation() <= 11) {
				status_t vblankStatus = wait_for_active_pipe_surface_latches(sharedInfo.frame_buffer_offset);
				if (vblankStatus != B_OK) {
					ERROR("%s: Rollback surface latch was not confirmed (%"
						B_PRId32 "); retaining both framebuffer allocations\n",
						__func__, vblankStatus);
					rollbackSucceeded = false;
				}
			}
		}
		if (!rollbackSucceeded) {
			// A failed rollback leaves the display state uncertain. Keep both
			// allocations registered and request display-off rather than risk
			// freeing storage that scanout may still reference.
			set_display_power_mode(B_DPMS_OFF);
			ERROR("%s: Modeset rollback was not confirmed; retaining framebuffer "
				"allocations and leaving display power off\n", __func__);
			if (oldFrameBuffer == 0) {
				// First modeset: retain the newly allocated surface because
				// hardware may have latched it before the port failure.
				sharedInfo.frame_buffer = base;
				sharedInfo.frame_buffer_offset = (uint32)apertureOffset;
			}
		}

		if (engineLockHeld)
			release_lock(&sharedInfo.engine_lock);

		if (rollbackSucceeded) {
			status_t freeStatus = intel_free_memory_checked(base);
			if (freeStatus != B_OK)
				ERROR("%s: Failed to free rejected framebuffer (%" B_PRId32 ")\n",
					__func__, freeStatus);
		}

		return modeStatus;
	}

	TRACE("%s: Port configuration completed successfully!\n", __func__);

	// We set the same color mode across all pipes
	program_pipe_color_modes(colorMode);

	// TODO: This may not be neccesary (see DPMS OFF at top)
	set_display_power_mode(sharedInfo.dpms_mode);

	// Changing bytes per row seems to be ignored if the plane/pipe is turned
	// off

	// Always set both pipes, just in case
	// TODO rework this when we get multiple head support with different
	// resolutions
	if (sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE)) {
		write32(INTEL_DISPLAY_A_BYTES_PER_ROW, bytesPerRow >> 6);
		write32(INTEL_DISPLAY_B_BYTES_PER_ROW, bytesPerRow >> 6);
	} else {
		write32(INTEL_DISPLAY_A_BYTES_PER_ROW, bytesPerRow);
		write32(INTEL_DISPLAY_B_BYTES_PER_ROW, bytesPerRow);
	}

	// update shared info
	sharedInfo.current_mode = target;
	sharedInfo.bytes_per_row = bytesPerRow;
	sharedInfo.bits_per_pixel = bitsPerPixel;

	status_t framebufferStatus = set_frame_buffer_base();
	if (framebufferStatus != B_OK) {
		// A register-validation failure must never be reported as a successful
		// modeset, and neither allocation can be retired while scanout ownership
		// is uncertain. Keep both registered and leave the display powered off.
		ERROR("%s: Failed to program framebuffer registers (%" B_PRId32
			"); retaining old and new allocations\n", __func__, framebufferStatus);
		set_display_power_mode(B_DPMS_OFF);
		if (engineLockHeld)
			release_lock(&sharedInfo.engine_lock);
		return framebufferStatus;
	}
		// triggers writing back double-buffered registers
		// which is INTEL_DISPLAY_X_BYTES_PER_ROW only apparantly

	bool surfaceLatchConfirmed = true;
	if (sharedInfo.device_type.Generation() >= 8
		&& sharedInfo.device_type.Generation() <= 11) {
		status_t vblankStatus = wait_for_active_pipe_surface_latches(sharedInfo.frame_buffer_offset);
		if (vblankStatus != B_OK) {
			// The new mode is programmed, but without a per-pipe vblank
			// completion we cannot retire the old scanout surface safely.
			// Keep it allocated; the active framebuffer remains usable.
			surfaceLatchConfirmed = false;
			ERROR("%s: New surface latch was not confirmed (%" B_PRId32
				"); retaining previous framebuffer allocation\n",
				__func__, vblankStatus);
		}
	}

	if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)) {
		status_t cursorStatus = intel_haswell_cursor_restore();
		if (cursorStatus != B_OK)
			ERROR("%s: Unable to restore Haswell cursor on new pipe (%"
				B_PRId32 ")\n", __func__, cursorStatus);
	}

	// Second register dump
	//dump_registers();

	if (engineLockHeld)
		release_lock(&sharedInfo.engine_lock);

	// The new framebuffer is now active. Retire the previous allocation only
	// after CPU raster work was blocked across the metadata/mode transition.
	if (oldFrameBuffer != 0 && surfaceLatchConfirmed) {
		status_t freeStatus = intel_free_memory_checked(oldFrameBuffer);
		if (freeStatus != B_OK) {
			ERROR("%s: old framebuffer retained after failed post-modeset release "
				"(%" B_PRId32 ")\n", __func__, freeStatus);
		}
	}

	return B_OK;
}


status_t
intel_get_display_mode(display_mode* _currentMode)
{
	CALLED();

	*_currentMode = gInfo->shared_info->current_mode;

	// This seems unreliable. We should always know the current_mode
	//retrieve_current_mode(*_currentMode, INTEL_DISPLAY_A_PLL);
	return B_OK;
}


status_t
intel_get_preferred_mode(display_mode* preferredMode)
{
	TRACE("%s\n", __func__);
	display_mode mode;

	if (gInfo->has_edid || !gInfo->shared_info->got_vbt
			|| !gInfo->shared_info->device_type.IsMobile()) {
		return B_ERROR;
	}

	mode.timing = gInfo->shared_info->panel_timing;
	mode.space = B_RGB32;
	mode.virtual_width = mode.timing.h_display;
	mode.virtual_height = mode.timing.v_display;
	mode.h_display_start = 0;
	mode.v_display_start = 0;
	mode.flags = 0;
	memcpy(preferredMode, &mode, sizeof(mode));
	return B_OK;
}


status_t
intel_get_edid_info(void* info, size_t size, uint32* _version)
{
	if (!gInfo->has_edid)
		return B_ERROR;
	if (size < sizeof(struct edid1_info))
		return B_BUFFER_OVERFLOW;

	memcpy(info, &gInfo->edid_info, sizeof(struct edid1_info));
	*_version = EDID_VERSION_1;
	return B_OK;
}


// Get the backlight registers. We need the backlight frequency (we never write it, but we ned to
// know it's value as the duty cycle/brihtness level is proportional to it), and the duty cycle
// register (read to get the current backlight value, written to set it). On older generations,
// the two values are in the same register (16 bits each), on newer ones there are two separate
// registers.
static int32_t
intel_get_backlight_register(bool period)
{
	if (gInfo->shared_info->pch_info == INTEL_PCH_APL) {
		// Apollo Lake uses the BXT controller selected by the VBT. Controller
		// 1 requires the utility-pin PWM route; controller 0 is the primary.
		if (gInfo->shared_info->backlight_controller == 0) {
			if (period)
				return PCH_SOUTH_BLC_PWM_PERIOD;
			return PCH_SOUTH_BLC_PWM_DUTY_CYCLE;
		}
		if (gInfo->shared_info->backlight_controller == 1) {
			if (period)
				return BXT_BLC_PWM_PERIOD2;
			return BXT_BLC_PWM_DUTY_CYCLE2;
		}
		return -1;
	}
	if (gInfo->shared_info->pch_info >= INTEL_PCH_CNP) {
		if (period)
			return PCH_SOUTH_BLC_PWM_PERIOD;
		else
			return PCH_SOUTH_BLC_PWM_DUTY_CYCLE;
	} else if (gInfo->shared_info->pch_info >= INTEL_PCH_LPT)
		return BLC_PWM_PCH_CTL2;

	if (gInfo->shared_info->pch_info == INTEL_PCH_NONE)
		return MCH_BLC_PWM_CTL;

	// FIXME this mixup of south and north registers seems very strange; it should either be
	// a single register with both period and duty in it, or two separate registers.
	if (period)
		return PCH_SOUTH_BLC_PWM_PERIOD;
	else
		return PCH_BLC_PWM_CTL;
}


// VBT stores minimum brightness as a 0..255 coefficient, not as a
// hardware PWM count. Keep the same conservative cap used by i915 (64/255)
// and scale it to the active controller period before comparing it with duty.
static uint32_t
intel_backlight_minimum_duty(uint32_t period)
{
	uint32_t minimum = std::min((uint32_t)gInfo->shared_info->min_brightness,
		(uint32_t)64);
	return (uint32_t)(((uint64)minimum * period) / 255);
}


/*
 * Read the firmware-selected PWM increment. These are read-only checks:
 * changing either chicken register after firmware setup can alter the
 * programmed backlight frequency and is deliberately outside this path.
 */
static status_t
intel_get_legacy_pch_pwm_increment(bool* alternate)
{
	if (alternate == NULL)
		return B_BAD_VALUE;

	switch (gInfo->shared_info->pch_info) {
		case INTEL_PCH_LPT:
			*alternate = (read32(INTEL_SOUTH_CHICKEN2)
				& INTEL_LPT_PWM_GRANULARITY) != 0;
			return B_OK;
		case INTEL_PCH_SPT:
			*alternate = (read32(INTEL_SOUTH_CHICKEN1)
				& INTEL_SPT_PWM_GRANULARITY) != 0;
			return B_OK;
		default:
			return B_NOT_SUPPORTED;
	}
}


/*
 * Validate the VBT PWM frequency against the clock and increment selected
 * by firmware. The active period remains authoritative and is never changed.
 */
static status_t
intel_validate_legacy_pch_pwm_period(uint32_t activePeriod)
{
	if (activePeriod == 0)
		return B_NOT_SUPPORTED;

	bool alternate = false;
	status_t status = intel_get_legacy_pch_pwm_increment(&alternate);
	if (status != B_OK)
		return status;

	uint32_t expectedPeriod = 0;
	uint32_t frequency = gInfo->shared_info->backlight_pwm_frequency;
	bool valid = false;

	switch (gInfo->shared_info->pch_info) {
		case INTEL_PCH_LPT:
			valid = intel_lpt_backlight_pwm_period(
				gInfo->shared_info->backlight_pch_high_performance,
				frequency, alternate, &expectedPeriod);
			break;
		case INTEL_PCH_SPT:
			valid = intel_spt_backlight_pwm_period(frequency,
				alternate, &expectedPeriod);
			break;
		default:
			return B_NOT_SUPPORTED;
	}

	if (!valid || expectedPeriod == 0)
		return B_NOT_SUPPORTED;

	TRACE("%s: PWM period active=%" B_PRIu32 " expected=%" B_PRIu32
		" increment=%s\n", __func__, activePeriod, expectedPeriod,
		alternate ? "alternate" : "default");

	if (activePeriod != expectedPeriod)
		return B_NOT_SUPPORTED;

	return B_OK;
}


/*
 * Validate the firmware-owned active period before changing legacy PWM duty.
 * The live period is authoritative; do not rewrite it based on VBT frequency.
 */
static status_t
intel_validate_legacy_backlight_pwm_period(uint32_t activePeriod)
{
	const int generation = gInfo->shared_info->device_type.Generation();
	if (generation < 2 || generation > 4)
		return B_OK;

	// i915 treats the live PWM maximum register as authoritative. VBT's
	// frequency is a programming hint/fallback, not a requirement that the
	// firmware-programmed period exactly equal a recomputed value. This
	// driver only changes duty; it never rewrites the active period.
	return intel_legacy_backlight_active_period_valid(generation,
		activePeriod) ? B_OK : B_NOT_SUPPORTED;
}


/*
 * VLV/CHV expose independent PWM controllers for pipes A and B. Select the
 * only enabled controller; if firmware left both enabled or both disabled,
 * do not guess which panel controller owns the backlight.
 */
static status_t
intel_get_vlv_backlight_registers(int32_t* periodRegister,
	int32_t* dutyRegister, bool* activeLow)
{
	if (periodRegister == NULL || dutyRegister == NULL || activeLow == NULL)
		return B_BAD_VALUE;

	uint32 controlA = read32(VLV_BLC_PWM_CTL2_A);
	uint32 controlB = read32(VLV_BLC_PWM_CTL2_B);
	uint32 pipe;
	if (!intel_backlight_select_enabled_pipe(
			(controlA & BLM_PWM_ENABLE) != 0,
			(controlB & BLM_PWM_ENABLE) != 0, &pipe)) {
		TRACE("%s: no unique enabled VLV/CHV PWM pipe (A=%08" B_PRIx32
			" B=%08" B_PRIx32 ")\n", __func__, controlA, controlB);
		return B_NOT_SUPPORTED;
	}

	if (pipe == 0) {
		*periodRegister = VLV_BLC_PWM_CTL_A;
		*dutyRegister = VLV_BLC_PWM_CTL_A;
		*activeLow = intel_backlight_pwm_active_low(controlA, BLM_POLARITY_I965);
	} else {
		*periodRegister = VLV_BLC_PWM_CTL_B;
		*dutyRegister = VLV_BLC_PWM_CTL_B;
		*activeLow = intel_backlight_pwm_active_low(controlB, BLM_POLARITY_I965);
	}

	return B_OK;
}


/*
 * VLV/CHV select either the S0ix reference clock or the display raw clock
 * through CBR1_VLV. The S0ix source is fixed; raw-clock mode uses the
 * CCK-derived HRAWCLK and fails closed if that clock is unavailable.
 */
static status_t
intel_validate_vlv_backlight_pwm_period(uint32_t activePeriod)
{
	if (activePeriod == 0)
		return B_NOT_SUPPORTED;

	bool rawClockSelected = (read32(INTEL_CBR1_VLV)
		& INTEL_CBR_PWM_CLOCK_MUX_SELECT) != 0;
	uint32_t expectedPeriod = 0;
	if (!intel_vlv_backlight_pwm_period(
			gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV),
			rawClockSelected, gInfo->shared_info->hraw_clock,
			gInfo->shared_info->backlight_pwm_frequency, &expectedPeriod)
		|| expectedPeriod == 0) {
		return B_NOT_SUPPORTED;
	}

	TRACE("%s: PWM period active=%" B_PRIu32 " expected=%" B_PRIu32
		" clock=%s\n", __func__, activePeriod, expectedPeriod,
		rawClockSelected ? "raw" : "S0ix");

	return activePeriod == expectedPeriod ? B_OK : B_NOT_SUPPORTED;
}


/*
 * Read polarity from the register that owns it on each legacy controller.
 * Pineview stores it in the low bit of BLC_PWM_CTL; Gen4 uses the companion
 * BLC_PWM_CTL2 register; split-PCH platforms use the PCH control register.
 * VLV/CHV select their pipe-qualified control block from the unique enabled
 * PWM controller before entering the brightness path.
 */
static bool
intel_legacy_backlight_active_low()
{
	const DeviceType& deviceType = gInfo->shared_info->device_type;

	if (gInfo->shared_info->pch_info > INTEL_PCH_NONE
		&& gInfo->shared_info->pch_info < INTEL_PCH_CNP) {
		return intel_backlight_pwm_active_low(
			read32(BLC_PWM_PCH_CTL1), BLM_PCH_POLARITY);
	}

	if (deviceType.InGroup(INTEL_GROUP_PIN)) {
		return intel_backlight_pwm_active_low(read32(MCH_BLC_PWM_CTL), BLM_POLARITY_PNV);
	}

	if (deviceType.Generation() == 4) {
		return intel_backlight_pwm_active_low(read32(MCH_BLC_PWM_CTL2), BLM_POLARITY_I965);
	}

	return false;
}


status_t
intel_set_brightness(float brightness)
{
	CALLED();

	// Use a positive range test so NaN is rejected as well. Comparisons
	// against NaN are false, which would otherwise let it reach the float-to-
	// integer conversion used for the hardware duty-cycle value.
	if (!(brightness >= 0 && brightness <= 1))
		return B_BAD_VALUE;

	int32_t periodRegister = intel_get_backlight_register(true);
	int32_t dutyRegister = intel_get_backlight_register(false);
	if (periodRegister < 0 || dutyRegister < 0)
		return B_NOT_SUPPORTED;
	bool activeLow = false;
	const bool vlvBacklight = gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV)
		|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV);
	if (vlvBacklight && intel_get_vlv_backlight_registers(&periodRegister,
			dutyRegister, &activeLow) != B_OK) {
		return B_NOT_SUPPORTED;
	}

	// The "duty cycle" is a proportion of the period (0 = backlight off,
	// period = maximum brightness).
	// Additionally we don't want it to be completely 0 here, because then
	// it becomes hard to turn the display on again (at least until we get
	// working ACPI keyboard shortcuts for this). So always keep the backlight
	// at least a little bit on for now.

	if (gInfo->shared_info->pch_info >= INTEL_PCH_CNP) {
		// CNP and later PCH platforms derive their PWM period from the
		// detected display raw clock. Validate the VBT frequency against the
		// 16-bit period field, but retain the firmware-programmed period as
		// the source of truth; this path never changes the controller period.
		uint32_t expectedPeriod;
		bool periodValid = gInfo->shared_info->pch_info == INTEL_PCH_APL
			? intel_bxt_backlight_pwm_period(
				gInfo->shared_info->backlight_pwm_frequency, &expectedPeriod)
			: intel_cnp_backlight_pwm_period(gInfo->shared_info->hraw_clock,
				gInfo->shared_info->backlight_pwm_frequency, &expectedPeriod);
		if (!periodValid) {
			return B_NOT_SUPPORTED;
		}

		// The controller must already be enabled by firmware or a
		// platform-specific initialization path. Updating duty while disabled
		// does not turn the controller on.
		uint32_t controlRegister = gInfo->shared_info->pch_info == INTEL_PCH_APL
			&& gInfo->shared_info->backlight_controller == 1
			? BXT_BLC_PWM_CONTROL2 : PCH_SOUTH_BLC_PWM_CONTROL;
		if (gInfo->shared_info->pch_info == INTEL_PCH_APL
			&& gInfo->shared_info->backlight_controller == 1
			&& !intel_bxt_util_pin_pwm_route_valid(read32(UTIL_PIN_CTL))) {
			return B_NOT_SUPPORTED;
		}
		uint32_t control = read32(controlRegister);
		if ((control & BLM_BXT_PWM_ENABLE) == 0)
			return B_NOT_SUPPORTED;
		activeLow = intel_backlight_pwm_active_low(control, BLM_BXT_PWM_POLARITY);

		uint32_t period = read32(periodRegister)
			& BLM_BXT_PWM_VALUE_MASK;
		if (period == 0 || period != expectedPeriod) {
			TRACE("%s: refusing brightness update: PWM period active=%" B_PRIu32
				" expected=%" B_PRIu32 "\n", __func__, period, expectedPeriod);
			return B_NOT_SUPPORTED;
		}

		uint32_t logicalDuty = (uint32_t)(period * brightness);
		logicalDuty = std::max(logicalDuty,
			intel_backlight_minimum_duty(period));
		uint32_t duty = intel_backlight_pwm_duty(logicalDuty, period,
			activeLow);

		write32(dutyRegister, duty);
	} else if (gInfo->shared_info->pch_info >= INTEL_PCH_LPT) {
		uint32_t period = read32(periodRegister) >> 16;
		if (intel_validate_legacy_pch_pwm_period(period) != B_OK)
			return B_NOT_SUPPORTED;

		if (gInfo->shared_info->pch_info == INTEL_PCH_LPT) {
			// On Lynx Point, PCH PWM ignores the PCH duty-cycle field until
			// override mode is selected. Do not change routing until a valid
			// period has been confirmed above.
			uint32_t pchCtl1 = read32(BLC_PWM_PCH_CTL1);
			if ((pchCtl1 & BLM_PCH_OVERRIDE_ENABLE) == 0) {
				write32(BLC_PWM_PCH_CTL1, pchCtl1 | BLM_PCH_OVERRIDE_ENABLE);
				// Posting read orders the override before the duty-cycle write.
				read32(BLC_PWM_PCH_CTL1);
			}
		}

		uint32_t duty = (uint32_t)(period * brightness) & 0xffff;
		duty = std::max(duty, intel_backlight_minimum_duty(period));
		if (duty > period)
			duty = period;

		// LPT/SPT polarity is controlled by the PCH PWM control register.
		// Convert only the duty count; preserve the active period.
		activeLow = intel_legacy_backlight_active_low();
		if (activeLow)
			duty = intel_backlight_pwm_duty(duty, period, true);

		write32(dutyRegister, duty | (period << 16));
	} else {
		// On older devices there is a single register with both period and duty cycle
		uint32 tmp = read32(periodRegister);
		bool legacyMode = false;
		if (gInfo->shared_info->device_type.Generation() == 2
			|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_915M)
			|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_945M)) {
			legacyMode = (tmp & BLM_LEGACY_MODE) != 0;
		}

		uint32_t period = tmp >> 16;
		if ((gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV)
				|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV))
			&& intel_validate_vlv_backlight_pwm_period(period) != B_OK) {
			return B_NOT_SUPPORTED;
		}

		uint32_t mask = 0xffff;
		uint32_t shift = 0;
		if (gInfo->shared_info->device_type.Generation() < 4) {
			// The low bit must be masked out because
			// it is apparently used for something else on some Atom machines (no
			// reference to that in the documentation that I know of).
			mask = 0xfffe;
			shift = 1;
			period = tmp >> 17;
		}

		if (intel_validate_legacy_backlight_pwm_period(period) != B_OK)
			return B_NOT_SUPPORTED;

		if (period == 0)
			return B_ERROR;

		if (legacyMode)
			period *= 0xff;
		uint32_t duty = (uint32_t)(period * brightness);
		if (legacyMode) {
			// In legacy (combination) mode the effective duty cycle is the PWM
			// duty cycle multiplied by the LPC value (1..255) in PCI config space.
			uint8 lpc = (uint8)((uint64)duty * 0xfe / period + 1);
			duty /= lpc;

			// set pci config reg with lpc
			intel_brightness_legacy brightnessLegacy;
			brightnessLegacy.magic = INTEL_PRIVATE_DATA_MAGIC;
			brightnessLegacy.lpc = lpc;
			ioctl(gInfo->device, INTEL_SET_BRIGHTNESS_LEGACY, &brightnessLegacy,
				sizeof(brightnessLegacy));
		}

		duty = std::max(duty, intel_backlight_minimum_duty(period));
		if (!vlvBacklight)
			activeLow = intel_legacy_backlight_active_low();
		if (activeLow && legacyMode)
			return B_NOT_SUPPORTED;
		if (activeLow)
			duty = intel_backlight_pwm_duty(duty, period, true);
		duty <<= shift;

		write32(dutyRegister, (duty & mask) | (tmp & ~mask));
	}

	return B_OK;
}


status_t
intel_get_brightness(float* brightness)
{
	CALLED();

	if (brightness == NULL)
		return B_BAD_VALUE;

	uint32_t duty;
	uint32_t period;
	int32_t periodRegister = intel_get_backlight_register(true);
	int32_t dutyRegister = intel_get_backlight_register(false);
	if (periodRegister < 0 || dutyRegister < 0)
		return B_NOT_SUPPORTED;
	bool activeLow = false;
	const bool vlvBacklight = gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV)
		|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV);
	if (vlvBacklight && intel_get_vlv_backlight_registers(&periodRegister,
			dutyRegister, &activeLow) != B_OK) {
		return B_NOT_SUPPORTED;
	}

	if (gInfo->shared_info->pch_info >= INTEL_PCH_CNP) {
		uint32_t expectedPeriod;
		bool periodValid = gInfo->shared_info->pch_info == INTEL_PCH_APL
			? intel_bxt_backlight_pwm_period(
				gInfo->shared_info->backlight_pwm_frequency, &expectedPeriod)
			: intel_cnp_backlight_pwm_period(gInfo->shared_info->hraw_clock,
				gInfo->shared_info->backlight_pwm_frequency, &expectedPeriod);
		if (!periodValid)
			return B_NOT_SUPPORTED;

		uint32_t controlRegister = gInfo->shared_info->pch_info == INTEL_PCH_APL
			&& gInfo->shared_info->backlight_controller == 1
			? BXT_BLC_PWM_CONTROL2 : PCH_SOUTH_BLC_PWM_CONTROL;
		if (gInfo->shared_info->pch_info == INTEL_PCH_APL
			&& gInfo->shared_info->backlight_controller == 1
			&& !intel_bxt_util_pin_pwm_route_valid(read32(UTIL_PIN_CTL))) {
			return B_NOT_SUPPORTED;
		}
		uint32_t control = read32(controlRegister);
		if ((control & BLM_BXT_PWM_ENABLE) == 0)
			return B_NOT_SUPPORTED;
		activeLow = intel_backlight_pwm_active_low(control, BLM_BXT_PWM_POLARITY);

		period = read32(periodRegister) & BLM_BXT_PWM_VALUE_MASK;
		duty = read32(dutyRegister) & BLM_BXT_PWM_VALUE_MASK;
		if (period == 0 || period != expectedPeriod) {
			TRACE("%s: refusing brightness read: PWM period active=%" B_PRIu32
				" expected=%" B_PRIu32 "\n", __func__, period, expectedPeriod);
			return B_NOT_SUPPORTED;
		}
	} else {
		uint32 tmp = read32(periodRegister);
		bool legacyMode = false;
		if (gInfo->shared_info->device_type.Generation() == 2
			|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_915M)
			|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_945M)) {
			legacyMode = (tmp & BLM_LEGACY_MODE) != 0;
		}
		period = tmp >> 16;
		uint32 activePeriod = period;
		if (gInfo->shared_info->device_type.Generation() < 4)
			activePeriod >>= 1;
		if (intel_validate_legacy_backlight_pwm_period(activePeriod) != B_OK)
			return B_NOT_SUPPORTED;
		if ((gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV)
				|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV))
			&& intel_validate_vlv_backlight_pwm_period(period) != B_OK) {
			return B_NOT_SUPPORTED;
		}
		if ((gInfo->shared_info->pch_info == INTEL_PCH_LPT
				|| gInfo->shared_info->pch_info == INTEL_PCH_SPT)
			&& intel_validate_legacy_pch_pwm_period(period) != B_OK) {
			return B_NOT_SUPPORTED;
		}
		if (gInfo->shared_info->pch_info == INTEL_PCH_LPT) {
			uint32 pchCtl1 = read32(BLC_PWM_PCH_CTL1);
			uint32 cpuCtl2 = read32(PCH_BLC_PWM_CTL2);
			bool cpuMode = (pchCtl1 & BLM_PCH_PWM_ENABLE) != 0
				&& (pchCtl1 & BLM_PCH_OVERRIDE_ENABLE) == 0
				&& (cpuCtl2 & BLM_PWM_ENABLE) != 0;
			duty = cpuMode ? read32(PCH_BLC_PWM_CTL) & 0xffff
				: read32(dutyRegister) & 0xffff;
			// The PCH control owns output polarity in both CPU-PWM and
			// PCH-override routing modes.
			activeLow = intel_backlight_pwm_active_low(pchCtl1, BLM_PCH_POLARITY);
		} else
			duty = read32(dutyRegister) & 0xffff;
		if (legacyMode) {
			period *= 0xff;

			// get lpc from pci config reg
			intel_brightness_legacy brightnessLegacy;
			brightnessLegacy.magic = INTEL_PRIVATE_DATA_MAGIC;
			ioctl(gInfo->device, INTEL_GET_BRIGHTNESS_LEGACY, &brightnessLegacy,
				sizeof(brightnessLegacy));
			duty *= brightnessLegacy.lpc;
		}
		if (gInfo->shared_info->device_type.Generation() < 4) {
			period >>= 1;
			duty >>= 1;
		}

		if (!vlvBacklight && gInfo->shared_info->pch_info != INTEL_PCH_LPT)
			activeLow = intel_legacy_backlight_active_low();
		if (activeLow && legacyMode)
			return B_NOT_SUPPORTED;
	}

	if (period == 0)
		return B_NOT_SUPPORTED;

	// Firmware can leave a stale duty value above the programmed period.
	// Report a bounded user-space value rather than brightness > 100%.
	if (duty > period)
		duty = period;

	if (activeLow)
		duty = intel_backlight_pwm_logical_duty(duty, period, true);

	*brightness = (float)duty / period;

	return B_OK;
}


status_t
intel_get_frame_buffer_config(frame_buffer_config* config)
{
	CALLED();

	uint32 offset = gInfo->shared_info->frame_buffer_offset;

	config->frame_buffer = gInfo->shared_info->graphics_memory + offset;
	config->frame_buffer_dma
		= (uint8*)gInfo->shared_info->physical_graphics_memory + offset;
	config->bytes_per_row = gInfo->shared_info->bytes_per_row;

	return B_OK;
}


status_t
intel_get_pixel_clock_limits(display_mode* mode, uint32* _low, uint32* _high)
{
	CALLED();

	if (_low != NULL) {
		// lower limit of about 48Hz vertical refresh
		uint32 totalClocks = (uint32)mode->timing.h_total
			* (uint32)mode->timing.v_total;
		uint32 low = (totalClocks * 48L) / 1000L;
		if (low < gInfo->shared_info->pll_info.min_frequency)
			low = gInfo->shared_info->pll_info.min_frequency;
		else if (low > gInfo->shared_info->pll_info.max_frequency)
			return B_ERROR;

		*_low = low;
	}

	if (_high != NULL)
		*_high = gInfo->shared_info->pll_info.max_frequency;

	return B_OK;
}


status_t
intel_move_display(uint16 horizontalStart, uint16 verticalStart)
{
	intel_shared_info &sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);

	display_mode &mode = sharedInfo.current_mode;
	const uint16 oldHorizontalStart = mode.h_display_start;
	const uint16 oldVerticalStart = mode.v_display_start;

	if (horizontalStart + mode.timing.h_display > mode.virtual_width
		|| verticalStart + mode.timing.v_display > mode.virtual_height)
		return B_BAD_VALUE;

	// Serialize the pan/offset update against CPU raster callbacks. The
	// surface registers arm the display-plane update, but changing the
	// viewport metadata while a renderer is using the shared framebuffer
	// would otherwise let a single operation straddle two viewport states.
	status_t status = acquire_lock(&sharedInfo.engine_lock);
	if (status != B_OK)
		return status;

	mode.h_display_start = horizontalStart;
	mode.v_display_start = verticalStart;

	status = set_frame_buffer_base();
	if (status != B_OK) {
		// The plane update may be partially latched. Restore the software
		// viewport metadata, preserve the allocation, and leave scanout off.
		mode.h_display_start = oldHorizontalStart;
		mode.v_display_start = oldVerticalStart;
		set_display_power_mode(B_DPMS_OFF);
		release_lock(&sharedInfo.engine_lock);
		return status;
	}

	release_lock(&sharedInfo.engine_lock);
	return B_OK;
}


status_t
intel_get_timing_constraints(display_timing_constraints* constraints)
{
	CALLED();
	return B_ERROR;
}


void
intel_set_indexed_colors(uint count, uint8 first, uint8* colors, uint32 flags)
{
	TRACE("%s(colors = %p, first = %u)\n", __func__, colors, first);

	if (colors == NULL)
		return;

	Autolock locker(gInfo->shared_info->accelerant_lock);

	for (; count-- > 0; first++) {
		uint32 color = colors[0] << 16 | colors[1] << 8 | colors[2];
		colors += 3;

		write32(INTEL_DISPLAY_A_PALETTE + first * sizeof(uint32), color);
		write32(INTEL_DISPLAY_B_PALETTE + first * sizeof(uint32), color);
	}
}
