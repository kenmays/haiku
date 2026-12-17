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


static void
set_frame_buffer_registers(uint32 offset)
{
	intel_shared_info &sharedInfo = *gInfo->shared_info;
	display_mode &mode = sharedInfo.current_mode;
	uint32 bytes_per_pixel = (sharedInfo.bits_per_pixel + 7) / 8;

	if (sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE)) {
		// Skylake and later use the universal-plane register layout. In
		// particular, 0x184 is not the legacy byte-addressed plane base:
		// PLANE_OFFSET is at INTEL_DISPLAY_A_OFFSET_HAS. Program all
		// non-arming fields before PLANE_SURF, which arms the double-buffered
		// plane update on Gen9+.
		write32(INTEL_DISPLAY_A_OFFSET_HAS + offset,
			((uint32)mode.v_display_start << 16)
				| (uint32)mode.h_display_start);
		read32(INTEL_DISPLAY_A_OFFSET_HAS + offset);
		if (sharedInfo.device_type.Generation() >= 12) {
			// Gen12 PLANE_SIZE is part of the double-buffered primary-plane
			// state and must be programmed before PLANE_SURF arms the update.
			uint32 planeSize = ((uint32)(mode.timing.v_display - 1) << 16)
				| (uint32)(mode.timing.h_display - 1);
			write32(INTEL_DISPLAY_A_IMAGE_SIZE + offset, planeSize);
			read32(INTEL_DISPLAY_A_IMAGE_SIZE + offset);
		}
		write32(INTEL_DISPLAY_A_POS + offset, 0);
		read32(INTEL_DISPLAY_A_POS + offset);
		write32(INTEL_DISPLAY_A_SURFACE + offset,
			sharedInfo.frame_buffer_offset);
		read32(INTEL_DISPLAY_A_SURFACE + offset);
	} else if (sharedInfo.device_type.InGroup(INTEL_GROUP_96x)
		|| sharedInfo.device_type.InGroup(INTEL_GROUP_G4x)
		|| sharedInfo.device_type.InGroup(INTEL_GROUP_ILK)
		|| sharedInfo.device_type.InFamily(INTEL_FAMILY_SER5)
		|| sharedInfo.device_type.InFamily(INTEL_FAMILY_SOC0)) {
		if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)
			|| sharedInfo.device_type.InGroup(INTEL_GROUP_BDW)) {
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
}


void
set_frame_buffer_base()
{
	// All active pipes currently share one framebuffer. Program every
	// universal-plane block available on the platform; PLANE_SURF is written
	// last by set_frame_buffer_registers() to arm each pipe's update.
	if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
		const uint32 planeOffsets[] = {0, INTEL_PLANE_OFFSET,
			INTEL_PLANE_OFFSET * 2, INTEL_PLANE_OFFSET * 3};
		uint32 pipeCount = gInfo->shared_info->device_type.Generation() >= 12
			? 4 : 3;
		for (uint32 i = 0; i < pipeCount && i < gInfo->pipe_count; i++) {
			if (gInfo->pipes[i] != NULL && gInfo->pipes[i]->IsEnabled())
				set_frame_buffer_registers(planeOffsets[i]);
		}
	} else {
		set_frame_buffer_registers(0);
		set_frame_buffer_registers(INTEL_DISPLAY_OFFSET);
	}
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


void
wait_for_vblank(void)
{
	acquire_sem_etc(gInfo->shared_info->vblank_sem, 1, B_RELATIVE_TIMEOUT,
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

	// Only the matching pipe's interrupt signals this semaphore.
	return acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, 21000);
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


status_t
intel_set_display_mode(display_mode* mode)
{
	if (mode == NULL)
		return B_BAD_VALUE;

	TRACE("%s(%" B_PRIu16 "x%" B_PRIu16 ", virtual: %" B_PRIu16 "x%" B_PRIu16 ")\n", __func__,
		mode->timing.h_display, mode->timing.v_display, mode->virtual_width, mode->virtual_height);

	display_mode target = *mode;

	if (intel_propose_display_mode(&target, &target, &target) != B_OK)
		return B_BAD_VALUE;

	// Tiger Lake's documented basic CPU-scanout profile is RGB-only. The
	// current accelerant does not program a C8 palette or RGB555 conversion.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL)
		&& target.space != B_RGB16_LITTLE
		&& target.space != B_RGB32_LITTLE) {
		return B_NOT_SUPPORTED;
	}

	uint32 colorMode, bytesPerRow, bitsPerPixel;
	get_color_space_format(target, colorMode, bytesPerRow, bitsPerPixel);

	// TODO: do not go further if the mode is identical to the current one.
	// This would avoid the screen being off when switching workspaces when they
	// have the same resolution.

	intel_shared_info &sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);

	// First register dump
	//dump_registers();

	// TODO: This may not be neccesary
	set_display_power_mode(B_DPMS_OFF);

	// Tiger Lake requires the power wells for all assigned pipes to be
	// enabled in PG1 -> PG2 -> PG3 -> PG4 -> PG5 order before pipe MMIO
	// programming. Fail closed rather than relying on firmware state.
	if (sharedInfo.device_type.InGroup(INTEL_GROUP_TGL)) {
		status_t status = enable_tgl_power_wells_for_assigned_pipes();
		if (status != B_OK)
			return status;
	}

	// free old and allocate new frame buffer in graphics memory

	intel_free_memory(sharedInfo.frame_buffer);

	addr_t base;
	if (intel_allocate_memory(bytesPerRow * target.virtual_height, 0,
			base) < B_OK) {
		// oh, how did that happen? Unfortunately, there is no really good way
		// back. Try to restore a framebuffer for the previous mode, at least.
		if (intel_allocate_memory(sharedInfo.current_mode.virtual_height
				* sharedInfo.bytes_per_row, 0, base) == B_OK) {
			sharedInfo.frame_buffer = base;
			sharedInfo.frame_buffer_offset = base
				- (addr_t)sharedInfo.graphics_memory;
			set_frame_buffer_base();
		}

		ERROR("%s: Failed to allocate framebuffer !\n", __func__);
		return B_NO_MEMORY;
	}

	// clear frame buffer before using it
	memset((uint8*)base, 0, bytesPerRow * target.virtual_height);
	sharedInfo.frame_buffer = base;
	sharedInfo.frame_buffer_offset = base - (addr_t)sharedInfo.graphics_memory;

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

	// Go over each port and set the display mode
	for (uint32 i = 0; i < gInfo->port_count; i++) {
		if (gInfo->ports[i] == NULL)
			continue;
		if (!gInfo->ports[i]->IsConnected())
			continue;

		status_t status = gInfo->ports[i]->SetDisplayMode(&target, colorMode);
		if (status != B_OK)
			ERROR("%s: Unable to set display mode!\n", __func__);
	}

	TRACE("%s: Port configuration completed successfully!\n", __func__);

	// We set the same color mode across all pipes
	program_pipe_color_modes(colorMode);

	// The Gen12 cursor register format differs from the legacy cursor path;
	// until native ARGB cursor allocation is implemented, use software cursor.
	if (sharedInfo.device_type.Generation() >= 12)
		disable_gen12_cursor();

	// Tiger Lake's documented basic DBUF mode must be programmed while
	// primary planes are blanked and before the next PLANE_SURF arm.
	if (sharedInfo.device_type.InGroup(INTEL_GROUP_TGL)) {
		status_t status = program_tgl_basic_display_buffers();
		if (status != B_OK) {
			TRACE("%s: keeping firmware DBUF configuration (status: %" B_PRId32 ")\n",
				__func__, status);
		}
	}

	if (sharedInfo.device_type.InGroup(INTEL_GROUP_TGL)) {
		// Program the complete double-buffered plane state while the planes
		// are still blanked. DPMS-on below enables the planes and arms the
		// update by writing PLANE_SURF last.
		sharedInfo.current_mode = target;
		sharedInfo.bytes_per_row = bytesPerRow;
		sharedInfo.bits_per_pixel = bitsPerPixel;

		const uint32 planeOffsets[] = {0, INTEL_PLANE_OFFSET,
			INTEL_PLANE_OFFSET * 2, INTEL_PLANE_OFFSET * 3};
		for (uint32 i = 0; i < 4 && i < gInfo->pipe_count; i++) {
			if (gInfo->pipes[i] != NULL && gInfo->pipes[i]->IsEnabled()) {
				write32(INTEL_DISPLAY_A_BYTES_PER_ROW + planeOffsets[i],
					bytesPerRow >> 6);
			}
		}

		set_display_power_mode(sharedInfo.dpms_mode);
	} else {
		// TODO: This may not be neccesary (see DPMS OFF at top)
		set_display_power_mode(sharedInfo.dpms_mode);

		// Changing bytes per row seems to be ignored if the plane/pipe is
		// turned off. Program every active pipe; all active pipes currently
		// share the same framebuffer and pitch.
		if (sharedInfo.device_type.InFamily(INTEL_FAMILY_LAKE)) {
			const uint32 planeOffsets[] = {0, INTEL_PLANE_OFFSET,
				INTEL_PLANE_OFFSET * 2, INTEL_PLANE_OFFSET * 3};
			uint32 pipeCount = sharedInfo.device_type.Generation() >= 12
				? 4 : 3;
			for (uint32 i = 0; i < pipeCount && i < gInfo->pipe_count; i++) {
				if (gInfo->pipes[i] != NULL && gInfo->pipes[i]->IsEnabled()) {
					write32(INTEL_DISPLAY_A_BYTES_PER_ROW + planeOffsets[i],
						bytesPerRow >> 6);
				}
			}
		} else {
			write32(INTEL_DISPLAY_A_BYTES_PER_ROW, bytesPerRow);
			write32(INTEL_DISPLAY_B_BYTES_PER_ROW, bytesPerRow);
		}

		// update shared info
		sharedInfo.current_mode = target;
		sharedInfo.bytes_per_row = bytesPerRow;
		sharedInfo.bits_per_pixel = bitsPerPixel;

		set_frame_buffer_base();
	}
		// triggers writing back double-buffered registers
		// which is INTEL_DISPLAY_X_BYTES_PER_ROW only apparantly

	// Second register dump
	//dump_registers();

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
		uint32_t pchCtl1 = 0;
		uint32_t cpuCtl2 = 0;
		bool cpuMode = false;
		uint32_t period;
		if (gInfo->shared_info->pch_info == INTEL_PCH_LPT) {
			pchCtl1 = read32(BLC_PWM_PCH_CTL1);
			cpuCtl2 = read32(PCH_BLC_PWM_CTL2);
			cpuMode = (pchCtl1 & BLM_PCH_PWM_ENABLE) != 0
				&& (pchCtl1 & BLM_PCH_OVERRIDE_ENABLE) == 0
				&& (cpuCtl2 & BLM_PWM_ENABLE) != 0;
		}
		period = cpuMode ? cpuCtl2 >> 16 : read32(periodRegister) >> 16;
		if (intel_validate_legacy_pch_pwm_period(period) != B_OK)
			return B_NOT_SUPPORTED;

		if (cpuMode) {
			// Migrate the currently active CPU PWM duty and period to the PCH
			// override register before changing the routing. This avoids a
			// brightness discontinuity when the override becomes active.
			uint32_t cpuDuty = read32(PCH_BLC_PWM_CTL) & 0xffff;
			write32(dutyRegister, cpuDuty | (period << 16));
			(void)read32(dutyRegister);
			write32(BLC_PWM_PCH_CTL1, pchCtl1 | BLM_PCH_OVERRIDE_ENABLE);
			(void)read32(BLC_PWM_PCH_CTL1);
			// Once the PCH override owns the output, disable CPU PWM so that
			// the two controllers cannot contend for the panel.
			write32(PCH_BLC_PWM_CTL2, cpuCtl2 & ~BLM_PWM_ENABLE);
			(void)read32(PCH_BLC_PWM_CTL2);
		} else if (gInfo->shared_info->pch_info == INTEL_PCH_LPT
			&& (pchCtl1 & BLM_PCH_OVERRIDE_ENABLE) == 0) {
			// Do not enable PCH override unless its active period was validated.
			write32(BLC_PWM_PCH_CTL1, pchCtl1 | BLM_PCH_OVERRIDE_ENABLE);
			(void)read32(BLC_PWM_PCH_CTL1);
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
		bool cpuMode = false;
		uint32 pchCtl1 = 0;
		uint32 cpuCtl2 = 0;
		if (gInfo->shared_info->pch_info == INTEL_PCH_LPT) {
			pchCtl1 = read32(BLC_PWM_PCH_CTL1);
			cpuCtl2 = read32(PCH_BLC_PWM_CTL2);
			cpuMode = (pchCtl1 & BLM_PCH_PWM_ENABLE) != 0
				&& (pchCtl1 & BLM_PCH_OVERRIDE_ENABLE) == 0
				&& (cpuCtl2 & BLM_PWM_ENABLE) != 0;
		}
		// In CPU-PWM mode the active period and duty belong to the CPU
		// controller. Never combine that duty with the PCH override period.
		period = cpuMode ? cpuCtl2 >> 16 : tmp >> 16;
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

	if (horizontalStart + mode.timing.h_display > mode.virtual_width
		|| verticalStart + mode.timing.v_display > mode.virtual_height)
		return B_BAD_VALUE;

	mode.h_display_start = horizontalStart;
	mode.v_display_start = verticalStart;

	set_frame_buffer_base();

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
