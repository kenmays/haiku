/*
 * Copyright 2006-2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "accelerant_protos.h"
#include "accelerant.h"
#include "haswell_cursor.h"

#include <string.h>


static status_t
get_haswell_cursor_pipe(haswell_cursor_registers& registers,
	pipe_index& selectedPipeIndex)
{
	Pipe* selectedPipe = NULL;
	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		Pipe* pipe = gInfo->pipes[i];
		if (pipe == NULL || !pipe->IsEnabled())
			continue;

		if (selectedPipe != NULL
			&& selectedPipe->Index() != pipe->Index())
			return B_NOT_SUPPORTED;
		selectedPipe = pipe;
		selectedPipeIndex = pipe->Index();
	}

	if (selectedPipe == NULL)
		return B_ENTRY_NOT_FOUND;

	if (!haswell_cursor_get_registers((uint32)selectedPipe->Index(),
			registers))
		return B_NOT_SUPPORTED;

	return B_OK;
}


static status_t
get_haswell_cursor_surface(uint32& graphicsAddress)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	addr_t base = (addr_t)sharedInfo.cursor_memory;
	addr_t aperture = (addr_t)sharedInfo.graphics_memory;
	addr_t allocationBase = sharedInfo.cursor_allocation_base;
	uint32 allocationSize = sharedInfo.cursor_allocation_size;
	uint64 offset = sharedInfo.cursor_buffer_offset;
	uint32 apertureSize = sharedInfo.graphics_memory_size;
	if (base == 0 || aperture == 0 || allocationBase == 0
		|| allocationBase < aperture || base != aperture + offset
		|| base < allocationBase)
		return B_BAD_DATA;

	uint32 expectedOffset = 0;
	if (!haswell_cursor_align_surface_offset(
			(uint64)(allocationBase - aperture), allocationSize,
			expectedOffset)
		|| expectedOffset != offset
		|| offset > apertureSize
		|| HASWELL_CURSOR_ALLOCATION_BYTES > apertureSize - offset
		|| !haswell_cursor_validate_surface(offset,
			HASWELL_CURSOR_ALLOCATION_BYTES))
		return B_BAD_DATA;

	// CUR_BASE takes a GGTT graphics address (the aperture offset), not the
	// CPU physical address of the backing pages.
	graphicsAddress = (uint32)offset;
	return B_OK;
}


static status_t
get_legacy_cursor_surface_base(uint32& graphicsAddress)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (sharedInfo.cursor_memory == NULL)
		return B_NO_INIT;

	if (sharedInfo.device_type.Generation() == 2) {
		// Gen2 cursor engines consume a physical/DMA address. The allocator
		// returns this separately from the GGTT aperture mapping.
		phys_addr_t physical = sharedInfo.physical_cursor_memory;
		if (physical == 0 || physical > UINT32_MAX
			|| (physical & (B_PAGE_SIZE - 1)) != 0)
			return B_BAD_DATA;
		graphicsAddress = (uint32)physical;
		return B_OK;
	}

	// Gen3 through Gen6 cursor engines consume a GGTT graphics address.
	// cursor_buffer_offset is only populated by the Haswell allocator, so
	// derive the legacy offset from the actual mapped cursor allocation.
	addr_t aperture = (addr_t)sharedInfo.graphics_memory;
	addr_t cursor = (addr_t)sharedInfo.cursor_memory;
	if (aperture == 0 || cursor < aperture)
		return B_BAD_DATA;

	uint64 offset = cursor - aperture;
	if (offset == 0 || offset > UINT32_MAX
		|| (offset & (B_PAGE_SIZE - 1)) != 0
		|| offset > sharedInfo.graphics_memory_size
		|| B_PAGE_SIZE > sharedInfo.graphics_memory_size - offset)
		return B_BAD_DATA;

	graphicsAddress = (uint32)offset;
	return B_OK;
}


static status_t
drain_pipe_cursor_vblank_notifications(pipe_index pipe)
{
	if (pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return B_BAD_VALUE;

	sem_id sem = gInfo->shared_info->haswell_pipe_vblank_sem[
		pipe - INTEL_PIPE_A];
	if (sem < B_OK)
		return B_NO_INIT;

	while (true) {
		status_t status = acquire_sem_etc(sem, 1, B_RELATIVE_TIMEOUT, 0);
		if (status == B_OK || status == B_INTERRUPTED)
			continue;
		return status == B_TIMED_OUT ? B_OK : status;
	}
}


static status_t
haswell_cursor_disable_all_active_pipes(bool waitForLatch)
{
	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		Pipe* pipe = gInfo->pipes[i];
		if (pipe == NULL || !pipe->IsEnabled())
			continue;

		haswell_cursor_registers registers;
		if (!haswell_cursor_get_registers((uint32)pipe->Index(),
				registers))
			return B_NOT_SUPPORTED;

		uint32 control = REGS_NORTH_PLANE_CONTROL | registers.control;
		uint32 fbcControl = REGS_NORTH_PLANE_CONTROL | registers.fbcControl;
		uint32 base = REGS_NORTH_PLANE_CONTROL | registers.base;
		uint32 live = REGS_NORTH_PLANE_CONTROL | registers.live;
		write32(fbcControl, 0);
		write32(control, 0);
		write32(base, 0);
		(void)read32(base);

		// Drain after arming the disable. A vblank between the register writes
		// and this drain is conservatively discarded, so the wait below can
		// only complete on a later frame after the disable was requested.
		if (waitForLatch) {
			status_t status = drain_pipe_cursor_vblank_notifications(
				(pipe_index)pipe->Index());
			if (status != B_OK)
				return status;
		}

		// A posted MMIO read only confirms that the disable was issued. The
		// live surface must be zero after this pipe's own subsequent vblank
		// before callers can overwrite or release cursor backing memory.
		if (waitForLatch) {
			status_t status = wait_for_pipe_vblank(
				(pipe_index)pipe->Index());
			if (status != B_OK)
				return status;
			if (read32(live) != 0)
				return B_BUSY;
		}
	}
	return B_OK;
}


static status_t
haswell_cursor_disable_on_pipe(const haswell_cursor_registers& registers,
	pipe_index pipe, bool waitForLatch)
{
	uint32 control = REGS_NORTH_PLANE_CONTROL | registers.control;
	uint32 fbcControl = REGS_NORTH_PLANE_CONTROL | registers.fbcControl;
	uint32 base = REGS_NORTH_PLANE_CONTROL | registers.base;
	uint32 live = REGS_NORTH_PLANE_CONTROL | registers.live;

	// Zero CUR_BASE with CUR_CTL disabled. CUR_SURFLIVE must become zero
	// after the armed double-buffer update before the image can be overwritten.
	write32(fbcControl, 0);
	write32(control, 0);
	write32(base, 0);
	(void)read32(base);

	// Drain only after the disable is posted. If vblank races with the MMIO
	// writes, its notification is discarded and we wait for the next frame;
	// this avoids accepting a pre-disable event as proof of retirement.
	if (waitForLatch) {
		status_t status = drain_pipe_cursor_vblank_notifications(pipe);
		if (status != B_OK)
			return status;
	}

	if (waitForLatch) {
		status_t status = wait_for_pipe_vblank(pipe);
		if (status != B_OK)
			return status;
		if (read32(live) != 0)
			return B_BUSY;
	}
	return B_OK;
}


status_t
intel_haswell_cursor_retire(void)
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	// Set this before requesting the power well: even that request can fail,
	// and teardown must then retain backing for any possibly active cursor.
	sharedInfo.haswell_cursor_retirement_pending = true;

	status_t powerStatus = intel_haswell_acquire_display_power_well();
	if (powerStatus != B_OK)
		return powerStatus;

	status_t status;
	// With no requested visible cursor, disable every active cursor plane.
	// No buffer is being retired or overwritten in this case, so this does
	// not depend on identifying which pipe signalled the shared vblank.
	if (!sharedInfo.cursor_visible || sharedInfo.cursor_memory == NULL) {
		status = haswell_cursor_disable_all_active_pipes(true);
	} else {
		haswell_cursor_registers registers;
		pipe_index pipe;
		status = get_haswell_cursor_pipe(registers, pipe);
		if (status == B_ENTRY_NOT_FOUND) {
			// No uniquely routed cursor pipe is discoverable. Disable and
			// verify every enabled pipe before releasing the shared surface.
			status = haswell_cursor_disable_all_active_pipes(true);
		} else if (status == B_OK) {
			status = haswell_cursor_disable_on_pipe(registers, pipe, true);
		}
	}

	if (status == B_OK)
		sharedInfo.haswell_cursor_retirement_pending = false;
	return status;
}


status_t
intel_haswell_cursor_restore(void)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	// Until a later successful retirement, the kernel must assume that a
	// partially programmed cursor may still be fetched by display hardware.
	sharedInfo.haswell_cursor_retirement_pending = true;

	status_t powerStatus = intel_haswell_acquire_display_power_well();
	if (powerStatus != B_OK)
		return powerStatus;

	uint32 graphicsAddress = 0;
	if (sharedInfo.cursor_memory != NULL) {
		status_t surfaceStatus = get_haswell_cursor_surface(graphicsAddress);
		if (surfaceStatus != B_OK)
			return surfaceStatus;
	} else if (sharedInfo.cursor_visible) {
		return B_BAD_DATA;
	}

	// A hidden cursor has no active fetch. Clear all enabled pipe cursor
	// controls so a modeset cannot inherit firmware cursor state.
	if (!sharedInfo.cursor_visible) {
		// Clear the teardown guard only after every enabled pipe has reached
		// its own vblank and CUR_BASE_SURFLIVE reads back as zero.
		status_t status = haswell_cursor_disable_all_active_pipes(true);
		if (status == B_OK)
			sharedInfo.haswell_cursor_retirement_pending = false;
		return status;
	}

	haswell_cursor_registers registers;
	pipe_index pipe;
	status_t status = get_haswell_cursor_pipe(registers, pipe);
	if (status == B_ENTRY_NOT_FOUND) {
		// A visible cursor cannot be reported as restored without a unique
		// active pipe route. Keep the retirement-pending guard set so kernel
		// teardown retains the backing allocation.
		return B_ENTRY_NOT_FOUND;
	}
	if (status != B_OK)
		return status;

	uint32 position;
	if (!haswell_cursor_intersects_display(sharedInfo.cursor_x,
			sharedInfo.cursor_y, sharedInfo.cursor_hot_x,
			sharedInfo.cursor_hot_y, sharedInfo.cursor_width,
			sharedInfo.cursor_height,
			sharedInfo.current_mode.timing.h_display,
			sharedInfo.current_mode.timing.v_display)) {
		return haswell_cursor_disable_on_pipe(registers, pipe, false);
	}

	if (!haswell_cursor_encode_position(sharedInfo.cursor_x,
			sharedInfo.cursor_y, sharedInfo.cursor_hot_x,
			sharedInfo.cursor_hot_y, position)) {
		// The hardware position fields cannot represent this location.
		// Keep the requested visibility state; a later move can restore it.
		return haswell_cursor_disable_on_pipe(registers, pipe, false);
	}

	uint32 control = REGS_NORTH_PLANE_CONTROL | registers.control;
	uint32 fbcControl = REGS_NORTH_PLANE_CONTROL | registers.fbcControl;
	uint32 base = REGS_NORTH_PLANE_CONTROL | registers.base;
	uint32 positionRegister = REGS_NORTH_PLANE_CONTROL | registers.position;

	uint32 fbcValue = 0;
	uint32 effectiveHeight = 0;
	if (!haswell_cursor_get_fbc_control(sharedInfo.cursor_format,
			sharedInfo.cursor_height, fbcValue, effectiveHeight))
		return B_BAD_VALUE;
	write32(fbcControl, fbcValue);
	write32(positionRegister, position);
	write32(control, sharedInfo.cursor_visible
		? HASWELL_CURSOR_CONTROL(sharedInfo.cursor_format) : 0);
	write32(base, graphicsAddress);
	(void)read32(base);
	return B_OK;
}


static status_t
haswell_set_cursor_shape(uint16 width, uint16 height, uint16 hotX,
	uint16 hotY, const uint8* andMask, const uint8* xorMask)
{
	if (width == 0 || height == 0 || width > HASWELL_CURSOR_SIZE
		|| height > HASWELL_CURSOR_SIZE || hotX >= width || hotY >= height
		|| andMask == NULL || xorMask == NULL)
		return B_BAD_VALUE;

	status_t status = intel_haswell_cursor_retire();
	if (status != B_OK)
		return status;

	uint32 graphicsAddress;
	status = get_haswell_cursor_surface(graphicsAddress);
	if (status != B_OK)
		return status;
	(void)graphicsAddress;

	uint8* data = gInfo->shared_info->cursor_memory;
	if (data == NULL)
		return B_BAD_DATA;

	uint32 cursorMode = haswell_cursor_and_invert_mode_for_size(width, height);
	uint32 cursorSize = haswell_cursor_size_for_mode(cursorMode);
	uint32 fbcValue = 0;
	uint32 effectiveHeight = 0;
	if (cursorMode == 0 || !haswell_cursor_get_fbc_control(cursorMode,
			height, fbcValue, effectiveHeight))
		return B_BAD_VALUE;
	if (cursorSize == 0)
		return B_BAD_VALUE;

	// Clear the maximum allocation; the selected hardware mode determines
	// the square surface stride and transparent padding.
	memset(data, 0, HASWELL_CURSOR_BYTES);

	uint32 byteWidth = (width + 7) / 8;
	for (uint32 y = 0; y < height; y++) {
		for (uint32 x = 0; x < width; x++) {
			uint8 bit = 0x80 >> (x & 7);
			bool andBit = (andMask[y * byteWidth + (x >> 3)] & bit) != 0;
			bool xorBit = (xorMask[y * byteWidth + (x >> 3)] & bit) != 0;

			((uint32*)data)[y * cursorSize + x]
				= haswell_cursor_mask_to_and_invert(andBit, xorBit);
		}
	}

	// The cursor surface is mapped write-combining; flush pixel stores before
	// CUR_BASE arms the new image for scanout.
	asm volatile("sfence" ::: "memory");

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	sharedInfo.cursor_hot_x = hotX;
	sharedInfo.cursor_hot_y = hotY;
	sharedInfo.cursor_format = cursorMode;
	sharedInfo.cursor_width = cursorSize;
	sharedInfo.cursor_height = effectiveHeight;

	return intel_haswell_cursor_restore();
}


static status_t
haswell_set_cursor_bitmap(uint16 width, uint16 height, uint16 hotX,
	uint16 hotY, color_space colorSpace, uint16 bytesPerRow,
	const uint8* bitmapData)
{
	if (width == 0 || height == 0 || width > HASWELL_CURSOR_SIZE
		|| height > HASWELL_CURSOR_SIZE || hotX >= width || hotY >= height
		|| bitmapData == NULL || bytesPerRow < width * 4)
		return B_BAD_VALUE;

	bool sourceBigEndian;
	bool sourceHasAlpha;
	switch (colorSpace) {
		case B_RGBA32:
			sourceBigEndian = false;
			sourceHasAlpha = true;
			break;
		case B_RGBA32_BIG:
			sourceBigEndian = true;
			sourceHasAlpha = true;
			break;
		case B_RGB32:
			sourceBigEndian = false;
			sourceHasAlpha = false;
			break;
		case B_RGB32_BIG:
			sourceBigEndian = true;
			sourceHasAlpha = false;
			break;
		default:
			return B_NOT_SUPPORTED;
	}

	status_t status = intel_haswell_cursor_retire();
	if (status != B_OK)
		return status;

	uint32 graphicsAddress;
	status = get_haswell_cursor_surface(graphicsAddress);
	if (status != B_OK)
		return status;

	uint8* data = gInfo->shared_info->cursor_memory;
	if (data == NULL)
		return B_BAD_DATA;

	uint32 cursorMode = haswell_cursor_mode_for_size(width, height);
	uint32 cursorSize = haswell_cursor_size_for_mode(cursorMode);
	uint32 fbcValue = 0;
	uint32 effectiveHeight = 0;
	if (cursorMode == 0 || !haswell_cursor_get_fbc_control(cursorMode,
			height, fbcValue, effectiveHeight))
		return B_BAD_VALUE;
	if (cursorSize == 0)
		return B_BAD_VALUE;

	memset(data, 0, HASWELL_CURSOR_BYTES);
	for (uint32 y = 0; y < height; y++) {
		const uint8* sourceRow = bitmapData + y * bytesPerRow;
		uint32* destinationRow = (uint32*)data
			+ y * cursorSize;
		for (uint32 x = 0; x < width; x++) {
			destinationRow[x] = haswell_cursor_convert_pixel(
				sourceRow + x * 4, sourceBigEndian, sourceHasAlpha);
		}
	}

	// Cursor memory is write-combining; flush the full ARGB image before
	// the CUR_BASE write arms it for display.
	asm volatile("sfence" ::: "memory");

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	sharedInfo.cursor_hot_x = hotX;
	sharedInfo.cursor_hot_y = hotY;
	sharedInfo.cursor_format = cursorMode;
	sharedInfo.cursor_width = cursorSize;
	sharedInfo.cursor_height = effectiveHeight;
	return intel_haswell_cursor_restore();
}


status_t
intel_set_cursor_bitmap(uint16 width, uint16 height, uint16 hotX,
	uint16 hotY, color_space colorSpace, uint16 bytesPerRow,
	const uint8* bitmapData)
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	Autolock locker(gInfo->shared_info->accelerant_lock);
	return haswell_set_cursor_bitmap(width, height, hotX, hotY,
		colorSpace, bytesPerRow, bitmapData);
}


status_t
intel_set_cursor_shape(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	const uint8* andMask, const uint8* xorMask)
{
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		Autolock locker(gInfo->shared_info->accelerant_lock);
		return haswell_set_cursor_shape(width, height, hotX, hotY,
			andMask, xorMask);
	}

	// Ivy Bridge and later use CUR_FBC_CTL at 0x700a0; it is not
	// the legacy CURSIZE register. Only Haswell has a separately audited
	// per-pipe implementation in this accelerant. Do not let the legacy
	// path corrupt cursor FBC state on other Gen7+ platforms.
	if (gInfo->shared_info->device_type.Generation() >= 7)
		return B_NOT_SUPPORTED;

	if (width == 0 || height == 0 || width > 64 || height > 64
		|| hotX >= width || hotY >= height || andMask == NULL
		|| xorMask == NULL)
		return B_BAD_VALUE;

	uint32 graphicsAddress;
	status_t baseStatus = get_legacy_cursor_surface_base(graphicsAddress);
	if (baseStatus != B_OK)
		return baseStatus;

	uint8* data = gInfo->shared_info->cursor_memory;
	if (data == NULL)
		return B_BAD_DATA;

	// On the legacy 845/865 cursor, base/size/stride can only be changed
	// while disabled. Disable and flush before touching the image.
	write32(INTEL_CURSOR_CONTROL, 0);
	(void)read32(INTEL_CURSOR_CONTROL);

	// In two-color mode, the data is ordered as follows (always 64 bit per
	// line):
	//	plane 1: line 0 (AND mask)
	//	plane 0: line 0 (XOR mask)
	//	plane 1: line 1 (AND mask)
	//	...
	//
	// The legacy hardware supports transparent and destination-invert
	// operations in addition to the two palette colors.

	uint8 byteWidth = (width + 7) / 8;

	for (int32 y = 0; y < height; y++) {
		for (int32 x = 0; x < byteWidth; x++) {
			data[16 * y + x] = andMask[byteWidth * y + x];
			data[16 * y + x + 8] = xorMask[byteWidth * y + x];
		}
	}

	write32(INTEL_CURSOR_PALETTE + 0, 0x00ffffff);
	write32(INTEL_CURSOR_PALETTE + 4, 0);

	gInfo->shared_info->cursor_format = CURSOR_FORMAT_2_COLORS;

	write32(INTEL_CURSOR_SIZE, height << 12 | width);
	write32(INTEL_CURSOR_BASE, graphicsAddress);
	(void)read32(INTEL_CURSOR_BASE);
	write32(INTEL_CURSOR_CONTROL,
		CURSOR_ENABLED | gInfo->shared_info->cursor_format);

	if (hotX != gInfo->shared_info->cursor_hot_x
		|| hotY != gInfo->shared_info->cursor_hot_y) {
		int32 x = read32(INTEL_CURSOR_POSITION);
		int32 y = x >> 16;
		x &= 0xffff;

		if (x & CURSOR_POSITION_NEGATIVE)
			x = -(x & CURSOR_POSITION_MASK);
		if (y & CURSOR_POSITION_NEGATIVE)
			y = -(y & CURSOR_POSITION_MASK);

		x += gInfo->shared_info->cursor_hot_x;
		y += gInfo->shared_info->cursor_hot_y;

		gInfo->shared_info->cursor_hot_x = hotX;
		gInfo->shared_info->cursor_hot_y = hotY;

		intel_move_cursor(x, y);
	}

	return B_OK;
}


void
intel_move_cursor(uint16 _x, uint16 _y)
{
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		Autolock locker(gInfo->shared_info->accelerant_lock);
		gInfo->shared_info->cursor_x = _x;
		gInfo->shared_info->cursor_y = _y;
		if (gInfo->shared_info->cursor_visible) {
			status_t status = intel_haswell_cursor_restore();
			if (status != B_OK) {
				ERROR("%s: Unable to move Haswell cursor (%" B_PRId32
					")\n", __func__, status);
			}
		}
		return;
	}

	// No generic pipe-qualified cursor register mapping exists for these
	// generations yet. Avoid writing the legacy Pipe A register block.
	if (gInfo->shared_info->device_type.Generation() >= 7)
		return;

	int32 x = (int32)_x - gInfo->shared_info->cursor_hot_x;
	int32 y = (int32)_y - gInfo->shared_info->cursor_hot_y;

	if (x < 0)
		x = -x | CURSOR_POSITION_NEGATIVE;
	if (y < 0)
		y = -y | CURSOR_POSITION_NEGATIVE;

	write32(INTEL_CURSOR_POSITION, (y << 16) | x);
}


void
intel_show_cursor(bool isVisible)
{
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		Autolock locker(gInfo->shared_info->accelerant_lock);
		if (gInfo->shared_info->cursor_visible == isVisible) {
			// The requested state is not proof of hardware state. Retry both
			// restore and retirement so stale firmware or a prior partial
			// register update cannot leave a cursor active while hidden.
			status_t status = isVisible
				? intel_haswell_cursor_restore()
				: intel_haswell_cursor_retire();
			if (status != B_OK) {
				ERROR("%s: Unable to retry Haswell cursor %s (%" B_PRId32
					")\n", __func__, isVisible ? "restore" : "retirement",
					status);
			}
			return;
		}

		if (!isVisible) {
			// Preserve the requested-visible state if the disable latch
			// cannot be confirmed; a later hide request can retry safely.
			if (intel_haswell_cursor_retire() == B_OK)
				gInfo->shared_info->cursor_visible = false;
		} else {
			gInfo->shared_info->cursor_visible = true;
			status_t status = intel_haswell_cursor_restore();
			if (status != B_OK) {
				// Keep the requested-visible state so a hide can still retire
				// potentially active hardware, and a repeated show can retry.
				ERROR("%s: Unable to restore Haswell cursor (%" B_PRId32
					")\n", __func__, status);
			}
		}
		return;
	}

	// Keep the unimplemented generations fail-closed. In particular, the
	// legacy control/size sequence is not valid for Ivy Bridge+ cursor FBC.
	if (gInfo->shared_info->device_type.Generation() >= 7)
		return;

	if (gInfo->shared_info->cursor_visible == isVisible)
		return;

	if (isVisible) {
		uint32 graphicsAddress;
		status_t status = get_legacy_cursor_surface_base(graphicsAddress);
		if (status != B_OK) {
			ERROR("%s: Unable to resolve legacy cursor surface (%"
				B_PRId32 ")\\n", __func__, status);
			return;
		}
		write32(INTEL_CURSOR_BASE, graphicsAddress);
		(void)read32(INTEL_CURSOR_BASE);
	}
	write32(INTEL_CURSOR_CONTROL, (isVisible ? CURSOR_ENABLED : 0)
		| gInfo->shared_info->cursor_format);
	(void)read32(INTEL_CURSOR_CONTROL);

	gInfo->shared_info->cursor_visible = isVisible;
}
