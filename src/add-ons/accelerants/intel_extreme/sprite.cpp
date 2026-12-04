/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Haswell Gen7.5 display sprite-plane lifecycle.
 */

#include "accelerant.h"
#include "haswell_power_well.h"
#include "haswell_sprite_format.h"
#include "haswell_sprite_lifecycle.h"

#include <Debug.h>
#include <OS.h>

#define ERROR(x...) _sPrintf("intel_extreme: " x)


/*
 * Request the Haswell global display power well through the driver-owned
 * PWR_WELL_CTL2 register. The request is retained for the lifetime of the
 * active display engine: sprite retirement alone is not sufficient evidence
 * that the primary display pipe no longer needs the well.
 *
 * The 1 ms software bound is a fail-safe for this accelerant path, not an
 * Intel-specified power-well latency. The caller holds accelerant_lock.
 */
static status_t
acquire_sprite_display_power_well(intel_shared_info& sharedInfo)
{
	uint32 value = read32(HSW_PWR_WELL_CTL2);
	if (!haswell_display_power_well_is_requested_by_driver(value)) {
		write32(HSW_PWR_WELL_CTL2,
			haswell_display_power_well_request_value(value));
		(void)read32(HSW_PWR_WELL_CTL2);
	}
	sharedInfo.haswell_sprite_power_well_requested = true;

	bigtime_t startTime = system_time();
	while (system_time() - startTime < 1000) {
		if (haswell_display_power_well_is_enabled(
				read32(HSW_PWR_WELL_CTL2))) {
			return B_OK;
		}
		snooze(1);
	}

	// Keep the request asserted after a timeout. Clearing it here could
	// race a delayed power transition or another in-flight display operation.
	return B_TIMED_OUT;
}


status_t
intel_haswell_acquire_display_power_well(void)
{
	return acquire_sprite_display_power_well(*gInfo->shared_info);
}


/*
 * Drop only our global display power-well request after DPMS has disabled
 * every pipe. We do not wait for the state bit to clear: BIOS/KVMR/DEBUG may
 * still request the same well. All checks and the request update are made
 * under accelerant_lock, shared with modeset and sprite lifecycle operations.
 */
status_t
intel_haswell_release_display_power_well(void)
{
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return B_NO_INIT;

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	if (!sharedInfo.haswell_sprite_power_well_requested)
		return B_OK;

	bool noSpriteFetchReferences
		= sharedInfo.haswell_sprite_state == HASWELL_SPRITE_DISABLED
		&& sharedInfo.haswell_sprite_buffer_base == 0;
	for (uint32 i = 0; i < 3 && noSpriteFetchReferences; i++) {
		const haswell_overlay_pipe_record& record
			= sharedInfo.haswell_overlay_pipes[i];
		bool safeUnprogrammedState
			= record.state == HASWELL_OVERLAY_PIPE_FREE
				|| record.state == HASWELL_OVERLAY_PIPE_ALLOCATED
				|| record.state == HASWELL_OVERLAY_PIPE_BUFFER_BOUND;
		if (!safeUnprogrammedState || record.pending_surface != 0
			|| record.retired_surface != 0) {
			noSpriteFetchReferences = false;
		}
	}

	bool allPipesDisabled = gInfo->pipe_count != 0;
	for (uint32 i = 0; i < gInfo->pipe_count && allPipesDisabled; i++) {
		if (gInfo->pipes[i] == NULL || gInfo->pipes[i]->IsEnabled())
			allPipesDisabled = false;
	}

	if (!haswell_display_power_well_can_release(
			sharedInfo.haswell_sprite_power_well_requested,
			allPipesDisabled, noSpriteFetchReferences)) {
		return B_BUSY;
	}

	uint32 value = read32(HSW_PWR_WELL_CTL2);
	if (haswell_display_power_well_is_requested_by_driver(value)) {
		write32(HSW_PWR_WELL_CTL2,
			haswell_display_power_well_release_value(value));
		value = read32(HSW_PWR_WELL_CTL2);
		if (haswell_display_power_well_is_requested_by_driver(value))
			return B_ERROR;
	}

	sharedInfo.haswell_sprite_power_well_requested = false;
	return B_OK;
}


/*
 * The caller must hold shared_info->accelerant_lock. The selected pipe has
 * its own retrace semaphore, so unrelated active pipes do not satisfy this
 * plane's update/retirement wait.
 */
static status_t
validate_sprite_route(pipe_index pipeIndex)
{
	if (pipeIndex != INTEL_PIPE_A && pipeIndex != INTEL_PIPE_B
		&& pipeIndex != INTEL_PIPE_C)
		return B_NOT_SUPPORTED;

	// The caller acquires and confirms the global display well before
	// querying pipe state or touching any sprite register.
	Pipe* pipe = NULL;
	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		if (gInfo->pipes[i] != NULL
			&& gInfo->pipes[i]->Index() == pipeIndex) {
			if (pipe != NULL)
				return B_BAD_DATA;
			pipe = gInfo->pipes[i];
		}
	}
	if (pipe == NULL || !pipe->IsEnabled())
		return B_BUSY;

	// Retrace is now pipe-qualified: unrelated enabled pipes cannot wake
	// this plane's latch wait. Still require one unambiguous connected owner
	// for the selected pipe because the overlay API supplies no pipe selector.
	uint32 owners = 0;
	for (uint32 i = 0; i < gInfo->port_count; i++) {
		Port* port = gInfo->ports[i];
		if (port == NULL || !port->IsConnected())
			continue;
		Pipe* assignedPipe = port->GetPipe();
		if (assignedPipe == NULL)
			return B_BUSY;
		if (assignedPipe == pipe)
			owners++;
	}

	return owners == 1 ? B_OK : B_BUSY;
}


/*
 * Validate ownership metadata before touching the plane. A non-disabled
 * lifecycle state must always describe one live graphics-aperture
 * allocation; otherwise we cannot prove which memory the sprite fetches.
 * The caller holds accelerant_lock.
 */
static status_t
validate_sprite_allocation(const intel_shared_info& sharedInfo,
	uint32& bufferOffset)
{
	addr_t bufferBase = sharedInfo.haswell_sprite_buffer_base;
	bufferOffset = sharedInfo.haswell_sprite_buffer_offset;

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	if (bufferBase == 0 || sharedInfo.graphics_memory == NULL
		|| sharedInfo.haswell_sprite_buffer_size == 0
		|| bufferBase < apertureBase) {
		return B_BAD_DATA;
	}

	uint64 offset = (uint64)(bufferBase - apertureBase);
	if (offset != bufferOffset
		|| offset > sharedInfo.graphics_memory_size
		|| sharedInfo.haswell_sprite_buffer_size
			> sharedInfo.graphics_memory_size - offset
		|| (offset & 0xfff) != 0
		|| sharedInfo.haswell_sprite_stride == 0
		|| sharedInfo.haswell_sprite_stride > HASWELL_SPRITE_STRIDE_MAX
		|| (sharedInfo.haswell_sprite_stride
			& (HASWELL_SPRITE_STRIDE_ALIGNMENT - 1)) != 0) {
		return B_BAD_DATA;
	}

	return B_OK;
}


static status_t haswell_sprite_disable();


/*
 * The shared vblank semaphore can contain a notification from before a
 * sprite update was armed. Drain queued notifications after the posting
 * read; waiting after that point guarantees at least one later retrace.
 */
static status_t
drain_pending_vblank_notifications(pipe_index pipe)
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


/*
 * Activate one caller-owned overlay buffer on the uniquely routed Haswell
 * sprite plane. The caller's overlay_buffer memory is already allocated in
 * the GART aperture; this routine takes temporary shared ownership only for
 * the duration of scanout. The caller must hold no other accelerant lock.
 */
status_t
intel_haswell_sprite_configure(const overlay_buffer* buffer,
	const overlay_window* window, const overlay_view* view)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	// A null window/view is the public hide request. Hiding retires the
	// scanout ownership but leaves the caller's buffer allocation intact.
	if (window == NULL || view == NULL)
		return intel_haswell_sprite_hide();
	if (buffer == NULL)
		return B_BAD_VALUE;

	overlay* sprite = (overlay*)buffer;
	if (&sprite->buffer != buffer
		|| sprite->haswell_magic != HASWELL_SPRITE_OVERLAY_MAGIC
		|| sprite->buffer_base == 0
		|| sprite->allocation_size == 0
		|| sprite->buffer.buffer != (void*)sprite->buffer_base) {
		return B_BAD_VALUE;
	}

	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	if (sharedInfo.graphics_memory == NULL
		|| sprite->buffer_base < apertureBase) {
		return B_BAD_DATA;
	}
	uint64 allocationOffset = sprite->buffer_base - apertureBase;
	if (allocationOffset != sprite->buffer_offset
		|| allocationOffset > sharedInfo.graphics_memory_size
		|| sprite->allocation_size
			> sharedInfo.graphics_memory_size - allocationOffset
		|| sprite->buffer.buffer_dma
			!= (void*)(sharedInfo.physical_graphics_memory
				+ sprite->buffer_offset)) {
		return B_BAD_DATA;
	}

	// The power well must be confirmed before Pipe::IsEnabled() or any
	// A/B/C display register access used by route validation.
	status_t status = acquire_sprite_display_power_well(sharedInfo);
	if (status != B_OK)
		return status;

	if (sharedInfo.haswell_sprite_state == HASWELL_SPRITE_DISABLED
		&& (sharedInfo.haswell_sprite_buffer_base != 0
			|| sharedInfo.haswell_sprite_buffer_offset != 0
			|| sharedInfo.haswell_sprite_buffer_size != 0
			|| sharedInfo.haswell_sprite_stride != 0)) {
		return B_BAD_DATA;
	}

	// Validate the candidate completely before retiring the currently
	// active sprite. A rejected reconfiguration must not blank a working
	// overlay or disturb its shared ownership metadata.
	pipe_index selectedPipe = INTEL_PIPE_ANY;
	Pipe* pipe = NULL;
	uint32 connectedOwners = 0;
	haswell_sprite_overlay_request request = {};
	haswell_sprite_overlay_geometry geometry = {};
	haswell_sprite_allocation_layout layout = {};
	haswell_sprite_descriptor descriptor = {};
	haswell_sprite_program program = {};
	uint32 stagedControl = 0;
	uint32 stagedSurface = 0;
	uint32 liveSurface = 0;
	bool displayReferencePinned = false;
	for (uint32 i = 0; i < gInfo->port_count; i++) {
		Port* port = gInfo->ports[i];
		if (port == NULL || !port->IsConnected())
			continue;
		Pipe* assigned = port->GetPipe();
		if (assigned == NULL) {
			status = B_BUSY;
			return status;
		}
		connectedOwners++;
		if (pipe == NULL)
			pipe = assigned;
		else if (pipe != assigned) {
			status = B_BUSY;
			return status;
		}
	}
	if (connectedOwners != 1 || pipe == NULL) {
		status = B_BUSY;
		return status;
	}
	selectedPipe = pipe->Index();
	status = validate_sprite_route(selectedPipe);
	if (status != B_OK)
		return status;

	request.window_x = window->h_start;
	request.window_y = window->v_start;
	request.window_width = window->width;
	request.window_height = window->height;
	request.view_x = view->h_start;
	request.view_y = view->v_start;
	request.view_width = view->width;
	request.view_height = view->height;
	request.buffer_width = buffer->width;
	request.buffer_height = buffer->height;
	request.pipe_width = sharedInfo.current_mode.timing.h_display;
	request.pipe_height = sharedInfo.current_mode.timing.v_display;
	request.clipped_left = window->offset_left;
	request.clipped_top = window->offset_top;
	request.clipped_right = window->offset_right;
	request.clipped_bottom = window->offset_bottom;
	request.feature_flags = window->flags;

	if (haswell_validate_sprite_overlay_request(request, geometry)
			!= HASWELL_SPRITE_VALID) {
		status = B_NOT_SUPPORTED;
		return status;
	}

	if (haswell_compute_sprite_allocation_layout(buffer->space,
			buffer->width, buffer->height, layout) != HASWELL_SPRITE_VALID
		|| layout.stride != buffer->bytes_per_row
		|| layout.allocation_size > sprite->allocation_size) {
		status = B_BAD_VALUE;
		return status;
	}

	descriptor.aperture_base = (addr_t)sharedInfo.graphics_memory;
	descriptor.aperture_size = sharedInfo.graphics_memory_size;
	descriptor.allocation_base = sprite->buffer_base;
	descriptor.allocation_size = sprite->allocation_size;
	descriptor.stride = layout.stride;
	descriptor.width = geometry.width;
	descriptor.height = geometry.height;
	descriptor.position_x = geometry.destination_x;
	descriptor.position_y = geometry.destination_y;
	descriptor.pipe_width = request.pipe_width;
	descriptor.pipe_height = request.pipe_height;

	if (haswell_build_sprite_program_for_color_space(selectedPipe,
			descriptor, buffer->space, program) != HASWELL_SPRITE_VALID) {
		status = B_BAD_VALUE;
		return status;
	}

	// Candidate geometry, allocation layout, color format and register image
	// are now validated. Only now retire the old buffer and reserve the shared
	// sprite lifecycle slot for the new allocation.
	if (sharedInfo.haswell_sprite_state == HASWELL_SPRITE_ACTIVE) {
		status_t retireStatus = haswell_sprite_disable();
		if (retireStatus != B_OK)
			return retireStatus;
	}
	if (!haswell_sprite_begin_allocation(sharedInfo.haswell_sprite_state))
		return B_BUSY;

	if (!haswell_sprite_begin_programming(sharedInfo.haswell_sprite_state)) {
		status = B_BAD_DATA;
		goto fail_before_mmio;
	}

	// The kernel pin is serialized with INTEL_FREE_GRAPHICS_MEMORY by the
	// allocation registry lock. Acquire it before any plane register can name
	// this allocation.
	status = intel_pin_display_allocation(sprite->buffer_base);
	if (status != B_OK)
		goto fail_before_mmio;
	displayReferencePinned = true;

	// Publish ownership metadata before programming the surface address.
	// If anything fails after the MMIO sequence begins, retirement can still
	// identify and pin the exact allocation that hardware may be fetching.
	sharedInfo.haswell_sprite_pipe = selectedPipe;
	sharedInfo.haswell_sprite_buffer_base = sprite->buffer_base;
	sharedInfo.haswell_sprite_buffer_offset = sprite->buffer_offset;
	sharedInfo.haswell_sprite_buffer_size = sprite->allocation_size;
	sharedInfo.haswell_sprite_stride = layout.stride;

	// Overlay clients write directly into the mapped aperture. Drain their
	// write-combining stores before SPR_SURF can make this allocation visible
	// to the display fetch engine.
	asm volatile("sfence" ::: "memory");
	for (uint32 i = 0; i < program.writeCount; i++)
		write32(program.writes[i].reg, program.writes[i].value);
	(void)read32(program.postingReadRegister);
	status = drain_pending_vblank_notifications(selectedPipe);
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return status;
	}

	status = wait_for_pipe_vblank(selectedPipe);
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return status;
	}

	stagedControl = read32(program.writes[7].reg);
	stagedSurface = read32(program.writes[8].reg);
	liveSurface = read32(
		selectedPipe == INTEL_PIPE_A ? HASWELL_SPRITE_A_SURFACE_LIVE
		: selectedPipe == INTEL_PIPE_B ? HASWELL_SPRITE_B_SURFACE_LIVE
		: HASWELL_SPRITE_C_SURFACE_LIVE);
	if (!haswell_sprite_program_is_latched(program, stagedControl,
			stagedSurface, liveSurface)) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return B_ERROR;
	}

	if (!haswell_sprite_publish_active(sharedInfo.haswell_sprite_state)) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return B_BAD_DATA;
	}
	return B_OK;

fail_before_mmio:
	// No MMIO surface write was issued, so this transaction owns no hardware
	// fetch reference. Undo the kernel pin before clearing software ownership.
	if (displayReferencePinned) {
		status_t unpinStatus = intel_unpin_display_allocation(sprite->buffer_base);
		if (unpinStatus != B_OK)
			return unpinStatus;
	}
	// Reservation was acquired only after candidate validation and old-surface
	// retirement, so no prior live allocation is being discarded here.
	sharedInfo.haswell_sprite_state = HASWELL_SPRITE_DISABLED;
	sharedInfo.haswell_sprite_pipe = INTEL_PIPE_ANY;
	sharedInfo.haswell_sprite_buffer_base = 0;
	sharedInfo.haswell_sprite_buffer_offset = 0;
	sharedInfo.haswell_sprite_buffer_size = 0;
	sharedInfo.haswell_sprite_stride = 0;
	return status;
}



/*
 * Configure one explicitly selected Haswell sprite plane. This path is
 * intentionally independent of the legacy global sprite owner and uses
 * PIPE_SRC readback for that pipe's actual active source dimensions rather
 * than sharedInfo.current_mode (which describes only the legacy/current
 * display mode and is not a per-pipe timing authority).
 *
 * The caller supplies a token already bound to this exact overlay buffer.
 * A plane must be hidden/retired before it can be rebound or configured
 * again. The caller must not hold accelerant_lock.
 */
status_t
intel_haswell_sprite_configure_pipe(haswell_overlay_token token,
	pipe_index pipeIndex, const overlay_buffer* buffer,
	const overlay_window* window, const overlay_view* view)
{
	if (gInfo == NULL || gInfo->shared_info == NULL || token == 0
		|| pipeIndex < INTEL_PIPE_A || pipeIndex > INTEL_PIPE_C
		|| buffer == NULL || window == NULL || view == NULL) {
		return B_BAD_VALUE;
	}

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	status_t status = acquire_sprite_display_power_well(sharedInfo);
	if (status != B_OK)
		return status;

	status = validate_sprite_route(pipeIndex);
	if (status != B_OK)
		return status;

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipeIndex - INTEL_PIPE_A];
	if (!haswell_overlay_validate_pipe_token(record, pipeIndex, token))
		return B_BAD_VALUE;
	if (record.state != HASWELL_OVERLAY_PIPE_BUFFER_BOUND)
		return B_BUSY;

	// The supplied buffer must be the same allocation whose lifetime
	// reference was published by the bind operation. Revalidate its object
	// identity and aperture metadata while holding the shared lock.
	const overlay* sprite = (const overlay*)buffer;
	if (&sprite->buffer != buffer
		|| sprite->haswell_magic != HASWELL_SPRITE_OVERLAY_MAGIC
		|| sprite->buffer_base == 0 || sprite->allocation_size == 0
		|| sprite->buffer.buffer != (void*)sprite->buffer_base
		|| sprite->buffer_base != record.buffer_base
		|| sprite->buffer_offset != record.buffer_offset
		|| sprite->allocation_size != record.buffer_size
		|| buffer->bytes_per_row != record.stride) {
		return B_BAD_VALUE;
	}

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	if (sharedInfo.graphics_memory == NULL
		|| sprite->buffer_base < apertureBase) {
		return B_BAD_DATA;
	}
	uint64 allocationOffset = sprite->buffer_base - apertureBase;
	if (allocationOffset != sprite->buffer_offset
		|| allocationOffset > sharedInfo.graphics_memory_size
		|| sprite->allocation_size
			> sharedInfo.graphics_memory_size - allocationOffset
		|| sprite->buffer.buffer_dma
			!= (void*)(sharedInfo.physical_graphics_memory
				+ sprite->buffer_offset)) {
		return B_BAD_DATA;
	}

	// PIPEASRC/B/C SRC are pipe-local source dimensions. Do not substitute
	// current_mode: that global value can describe a different pipe/timing.
	const uint32 pipeSourceRegister
		= (0x001c | REGS_NORTH_PIPE_AND_PORT)
			+ ((uint32)(pipeIndex - INTEL_PIPE_A) * 0x1000);
	uint32 pipeSource = read32(pipeSourceRegister);
	// Haswell PIPE_SRCSZ has a 13-bit horizontal minus-one field
	// [28:16] and a 12-bit vertical minus-one field [11:0]. Bits
	// [31:29] and [15:12] are reserved and must read back as zero.
	if ((pipeSource & 0xe000f000) != 0)
		return B_BAD_DATA;
	uint32 pipeWidth = ((pipeSource >> 16) & 0x1fff) + 1;
	uint32 pipeHeight = (pipeSource & 0x0fff) + 1;
	if (pipeWidth < 2 || pipeHeight < 2
		|| pipeWidth > 4096 || pipeHeight > 4096) {
		// The current accelerant does not yet prove that FBC and panel
		// fitting are disabled for this pipe. Haswell restricts source
		// widths above 4096 when either feature is enabled, so reject the
		// wider mode instead of assuming those global/pipe-local states.
		return B_NOT_SUPPORTED;
	}

	haswell_sprite_overlay_request request = {};
	haswell_sprite_overlay_geometry geometry = {};
	haswell_sprite_allocation_layout layout = {};
	haswell_sprite_descriptor descriptor = {};
	haswell_sprite_program program = {};

	request.window_x = window->h_start;
	request.window_y = window->v_start;
	request.window_width = window->width;
	request.window_height = window->height;
	request.view_x = view->h_start;
	request.view_y = view->v_start;
	request.view_width = view->width;
	request.view_height = view->height;
	request.buffer_width = buffer->width;
	request.buffer_height = buffer->height;
	request.pipe_width = pipeWidth;
	request.pipe_height = pipeHeight;
	request.clipped_left = window->offset_left;
	request.clipped_top = window->offset_top;
	request.clipped_right = window->offset_right;
	request.clipped_bottom = window->offset_bottom;
	request.feature_flags = window->flags;

	if (haswell_validate_sprite_overlay_request(request, geometry)
			!= HASWELL_SPRITE_VALID) {
		return B_NOT_SUPPORTED;
	}

	if (haswell_compute_sprite_allocation_layout(buffer->space,
			buffer->width, buffer->height, layout) != HASWELL_SPRITE_VALID
		|| layout.stride != buffer->bytes_per_row
		|| layout.stride != record.stride
		|| layout.allocation_size > record.buffer_size) {
		return B_BAD_VALUE;
	}

	descriptor.aperture_base = apertureBase;
	descriptor.aperture_size = sharedInfo.graphics_memory_size;
	descriptor.allocation_base = record.buffer_base;
	descriptor.allocation_size = record.buffer_size;
	descriptor.stride = record.stride;
	descriptor.width = geometry.width;
	descriptor.height = geometry.height;
	descriptor.position_x = geometry.destination_x;
	descriptor.position_y = geometry.destination_y;
	descriptor.pipe_width = pipeWidth;
	descriptor.pipe_height = pipeHeight;

	if (haswell_build_sprite_program_for_color_space(pipeIndex,
			descriptor, buffer->space, program) != HASWELL_SPRITE_VALID) {
		return B_BAD_VALUE;
	}

	uint32 controlRegister;
	uint32 strideRegister;
	uint32 positionRegister;
	uint32 sizeRegister;
	uint32 offsetRegister;
	uint32 keyValueRegister;
	uint32 keyMaskRegister;
	uint32 keyMaxRegister;
	uint32 surfaceRegister;
	if (!haswell_get_sprite_registers(pipeIndex, controlRegister,
			strideRegister, positionRegister, sizeRegister, offsetRegister,
			keyValueRegister, keyMaskRegister, keyMaxRegister,
			surfaceRegister)) {
		return B_NOT_SUPPORTED;
	}

	uint32 liveSurfaceRegister;
	switch (pipeIndex) {
		case INTEL_PIPE_A:
			liveSurfaceRegister = HASWELL_SPRITE_A_SURFACE_LIVE;
			break;
		case INTEL_PIPE_B:
			liveSurfaceRegister = HASWELL_SPRITE_B_SURFACE_LIVE;
			break;
		case INTEL_PIPE_C:
			liveSurfaceRegister = HASWELL_SPRITE_C_SURFACE_LIVE;
			break;
		default:
			return B_NOT_SUPPORTED;
	}

	// Refuse to overwrite firmware/foreign ownership. The pipe-specific
	// token record is the only authority this transaction may replace.
	if ((read32(controlRegister) & HASWELL_SPRITE_ENABLE) != 0
		|| read32(surfaceRegister) != 0
		|| read32(liveSurfaceRegister) != 0) {
		return B_BUSY;
	}

	if (!haswell_overlay_pipe_begin_programming(record, pipeIndex, token))
		return B_BUSY;

	// Static fields precede SPR_CTL; SPR_SURF is the final arm write. From
	// this point onward every failure preserves the allocation reference.
	// Flush CPU writes made by the overlay producer before the display plane
	// is allowed to fetch the allocation.
	asm volatile("sfence" ::: "memory");
	for (uint32 i = 0; i < program.writeCount; i++)
		write32(program.writes[i].reg, program.writes[i].value);
	(void)read32(program.postingReadRegister);

	status = drain_pending_vblank_notifications(pipeIndex);
	if (status == B_OK)
		status = wait_for_pipe_vblank(pipeIndex);
	if (status != B_OK) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return status;
	}

	uint32 stagedControl = read32(controlRegister);
	uint32 stagedSurface = read32(surfaceRegister);
	uint32 liveSurface = read32(liveSurfaceRegister);
	if (!haswell_sprite_program_is_latched(program, stagedControl,
			stagedSurface, liveSurface)) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_ERROR;
	}

	if (!haswell_overlay_pipe_publish_active(record, pipeIndex, token,
			stagedSurface, liveSurface)) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_BAD_DATA;
	}

	return B_OK;
}


static status_t
haswell_sprite_disable()
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	uint32 state = sharedInfo.haswell_sprite_state;
	if (state == HASWELL_SPRITE_DISABLED) {
		return sharedInfo.haswell_sprite_buffer_base == 0
				&& sharedInfo.haswell_sprite_buffer_offset == 0
				&& sharedInfo.haswell_sprite_buffer_size == 0
				&& sharedInfo.haswell_sprite_stride == 0
			? B_OK : B_BAD_DATA;
	}

	if (!haswell_sprite_can_retire(state)) {
		// A concurrent activation owns the shared slot. The caller holds
		// accelerant_lock, so this state cannot change during retirement.
		if (state == HASWELL_SPRITE_ALLOCATING
			|| state == HASWELL_SPRITE_PROGRAMMING) {
			return B_BUSY;
		}
		return B_BAD_DATA;
	}

	// Acquire the driver-owned global display power-well request before
	// any pipe/sprite MMIO. Do not release it here: the primary display
	// engine may still depend on the well after the sprite has retired.
	status_t status = acquire_sprite_display_power_well(sharedInfo);
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		ERROR("%s: display power well did not become ready; sprite remains pinned (%" B_PRId32 ")\n",
			__func__, status);
		return status;
	}

	pipe_index pipeIndex = (pipe_index)sharedInfo.haswell_sprite_pipe;
	status = validate_sprite_route(pipeIndex);
	if (status != B_OK) {
		ERROR("%s: refusing to retire sprite on unverified pipe %u: %" B_PRId32 "\n",
			__func__, (uint32)pipeIndex, status);
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return status;
	}

	uint32 control;
	uint32 keyValue;
	uint32 keyMask;
	uint32 keyMax;
	uint32 surface;
	uint32 liveSurface;
	switch (pipeIndex) {
		case INTEL_PIPE_A:
			control = HASWELL_SPRITE_A_CONTROL;
			keyValue = HASWELL_SPRITE_A_KEYVAL;
			keyMask = HASWELL_SPRITE_A_KEYMSK;
			keyMax = HASWELL_SPRITE_A_KEYMAX;
			surface = HASWELL_SPRITE_A_SURFACE;
			liveSurface = HASWELL_SPRITE_A_SURFACE_LIVE;
			break;
		case INTEL_PIPE_B:
			control = HASWELL_SPRITE_B_CONTROL;
			keyValue = HASWELL_SPRITE_B_KEYVAL;
			keyMask = HASWELL_SPRITE_B_KEYMSK;
			keyMax = HASWELL_SPRITE_B_KEYMAX;
			surface = HASWELL_SPRITE_B_SURFACE;
			liveSurface = HASWELL_SPRITE_B_SURFACE_LIVE;
			break;
		case INTEL_PIPE_C:
			// validate_sprite_route() has confirmed the global Haswell
			// display power well is on before any sprite register access.
			control = HASWELL_SPRITE_C_CONTROL;
			keyValue = HASWELL_SPRITE_C_KEYVAL;
			keyMask = HASWELL_SPRITE_C_KEYMSK;
			keyMax = HASWELL_SPRITE_C_KEYMAX;
			surface = HASWELL_SPRITE_C_SURFACE;
			liveSurface = HASWELL_SPRITE_C_SURFACE_LIVE;
			break;
		default:
			return B_NOT_SUPPORTED;
	}

	// Prove that the allocation metadata still describes the live sprite
	// before changing hardware. The shared lifecycle state is not sufficient
	// ownership proof on its own: firmware or another display client may have
	// changed the plane since the state was recorded.
	uint32 bufferOffset;
	status = validate_sprite_allocation(sharedInfo, bufferOffset);
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		ERROR("%s: invalid sprite allocation metadata; refusing MMIO disable\n",
			__func__);
		return status;
	}

	uint32 liveBeforeDisable = read32(liveSurface);
	uint32 controlBeforeDisable = read32(control);
	uint32 surfaceBeforeDisable = read32(surface);
	bool alreadyDisabled = liveBeforeDisable == 0
		&& (controlBeforeDisable & HASWELL_SPRITE_ENABLE) == 0
		&& surfaceBeforeDisable == 0;

	// A zero live surface means the plane is not currently fetching this
	// allocation, even if a failed transaction left nonzero staged values.
	if (!alreadyDisabled
		&& !haswell_sprite_live_surface_matches_owner(liveBeforeDisable,
			bufferOffset)) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		ERROR("%s: live sprite surface 0x%08" B_PRIx32
			" does not match owned allocation 0x%08" B_PRIx32
			"; refusing to alter another owner\n",
			__func__, liveBeforeDisable, bufferOffset);
		return B_BUSY;
	}

	if (!alreadyDisabled) {
		// Haswell sprite updates are double-buffered. Clear control, then
		// write the surface register to arm the disable at the next vblank.
		// The surface read is the posting read for both writes.
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_DISABLING;
		// The public Haiku overlay contract exposes no source or destination
		// keying on Haswell. Clear key state before arming disable so stale
		// firmware or previous-owner values cannot affect later scanout.
		write32(keyValue, 0);
		write32(keyMask, 0);
		write32(keyMax, 0);
		write32(control, 0);
		write32(surface, 0);
		(void)read32(surface);
		status = drain_pending_vblank_notifications(pipeIndex);
		if (status != B_OK) {
			sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
			return status;
		}

		status = wait_for_pipe_vblank(pipeIndex);
		if (status != B_OK) {
			// The plane may still be fetching the old allocation. Keep it
			// pinned; never free memory without confirming the latch point.
			sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
			ERROR("%s: vblank not confirmed; sprite buffer remains pinned (%" B_PRId32 ")\n",
				__func__, status);
			return status;
		}
	}

	// SPR_CTL and SPR_SURF reads return their programmed (first-stage)
	// values, not necessarily the values currently used by scanout. The
	// read-only SPR_SURFLIVE register is the hardware's live surface address.
	// Require the staged disable and the live base to both be zero before
	// relinquishing shared scanout ownership of the client allocation.
	if ((read32(control) & HASWELL_SPRITE_ENABLE) != 0
		|| read32(surface) != 0 || read32(liveSurface) != 0) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		ERROR("%s: sprite disable did not latch; buffer remains pinned\n",
			__func__);
		return B_ERROR;
	}

	status = intel_unpin_display_allocation(sharedInfo.haswell_sprite_buffer_base);
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		ERROR("%s: kernel display reference could not be released; retaining owner metadata\n",
			__func__);
		return status;
	}

	sharedInfo.haswell_sprite_buffer_base = 0;
	sharedInfo.haswell_sprite_buffer_offset = 0;
	sharedInfo.haswell_sprite_buffer_size = 0;
	sharedInfo.haswell_sprite_stride = 0;
	sharedInfo.haswell_sprite_pipe = INTEL_PIPE_ANY;
	sharedInfo.haswell_sprite_state = HASWELL_SPRITE_DISABLED;
	return B_OK;
}

/*
 * Modesetting must not disable or re-route a pipe while an extension-owned
 * sprite can still fetch its allocation. The caller holds accelerant_lock,
 * which serializes this check against configure/hide/retire and buffer release.
 *
 * BUFFER_BOUND is safe: it is a software reference which has never been
 * programmed into SPR_SURF. ACTIVE, transitional, and PINNED states block the
 * modeset until the owner has completed verified retirement. This deliberately
 * fails closed rather than trying to retire an extension plane from inside
 * the modeset lock and risking recursive locking or an unverified disable.
 */
status_t
intel_haswell_sprite_check_pipe_modeset_locked(void)
{
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return B_NO_INIT;

	const intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return B_NOT_SUPPORTED;

	for (uint32 i = 0; i < 3; i++) {
		const haswell_overlay_pipe_record& record
			= sharedInfo.haswell_overlay_pipes[i];
		switch (record.state) {
			case HASWELL_OVERLAY_PIPE_FREE:
			case HASWELL_OVERLAY_PIPE_ALLOCATED:
			case HASWELL_OVERLAY_PIPE_BUFFER_BOUND:
				break;
			case HASWELL_OVERLAY_PIPE_PROGRAMMING:
			case HASWELL_OVERLAY_PIPE_ACTIVE:
			case HASWELL_OVERLAY_PIPE_RETIRING:
			case HASWELL_OVERLAY_PIPE_PINNED:
			default:
				return B_BUSY;
		}
	}

	return B_OK;
}


/*
 * Retire one pipe-qualified extension owner. Unlike the legacy path this
 * touches only the selected A/B/C sprite registers and drops only that
 * record's reference after staged and live surface addresses are both zero.
 * The caller must not hold accelerant_lock.
 */
status_t
intel_haswell_sprite_retire_pipe(haswell_overlay_token token,
	pipe_index pipeIndex)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	if (!sharedInfo.device_type.InGroup(INTEL_GROUP_HAS)
		|| pipeIndex < INTEL_PIPE_A || pipeIndex > INTEL_PIPE_C || token == 0) {
		return B_BAD_VALUE;
	}

	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	status_t status = acquire_sprite_display_power_well(sharedInfo);
	if (status != B_OK)
		return status;

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipeIndex - INTEL_PIPE_A];
	if (!haswell_overlay_validate_pipe_token(record, pipeIndex, token))
		return B_BAD_VALUE;
	if (record.state != HASWELL_OVERLAY_PIPE_ACTIVE
		&& record.state != HASWELL_OVERLAY_PIPE_RETIRING
		&& record.state != HASWELL_OVERLAY_PIPE_PINNED) {
		return B_BUSY;
	}

	// A normal active pipe must still have an unambiguous route. During
	// modeset/teardown, however, the pipe may already be disabled. In that
	// case do not attempt a vblank wait or write its plane registers: later
	// readback below may release the reference only if hardware proves that
	// the plane is disabled and neither staged nor live surface names a
	// buffer. Otherwise preserve the reference as PINNED.
	Pipe* selectedPipe = NULL;
	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		if (gInfo->pipes[i] != NULL
			&& gInfo->pipes[i]->Index() == pipeIndex) {
			if (selectedPipe != NULL)
				return B_BAD_DATA;
			selectedPipe = gInfo->pipes[i];
		}
	}
	if (selectedPipe == NULL)
		return B_NO_INIT;
	bool pipeEnabled = selectedPipe->IsEnabled();
	if (pipeEnabled) {
		status = validate_sprite_route(pipeIndex);
		if (status != B_OK)
			return status;
	}

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	if (record.buffer_base == 0 || record.buffer_size == 0
		|| record.buffer_base < apertureBase || record.stride == 0
		|| record.stride > HASWELL_SPRITE_STRIDE_MAX
		|| (record.stride & (HASWELL_SPRITE_STRIDE_ALIGNMENT - 1)) != 0) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_BAD_DATA;
	}

	uint64 offset = record.buffer_base - apertureBase;
	if (offset != record.buffer_offset
		|| offset > sharedInfo.graphics_memory_size
		|| record.buffer_size > sharedInfo.graphics_memory_size - offset
		|| (offset & 0xfff) != 0) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_BAD_DATA;
	}

	uint32 control;
	uint32 keyValue;
	uint32 keyMask;
	uint32 keyMax;
	uint32 surface;
	uint32 liveSurface;
	switch (pipeIndex) {
		case INTEL_PIPE_A:
			control = HASWELL_SPRITE_A_CONTROL;
			keyValue = HASWELL_SPRITE_A_KEYVAL;
			keyMask = HASWELL_SPRITE_A_KEYMSK;
			keyMax = HASWELL_SPRITE_A_KEYMAX;
			surface = HASWELL_SPRITE_A_SURFACE;
			liveSurface = HASWELL_SPRITE_A_SURFACE_LIVE;
			break;
		case INTEL_PIPE_B:
			control = HASWELL_SPRITE_B_CONTROL;
			keyValue = HASWELL_SPRITE_B_KEYVAL;
			keyMask = HASWELL_SPRITE_B_KEYMSK;
			keyMax = HASWELL_SPRITE_B_KEYMAX;
			surface = HASWELL_SPRITE_B_SURFACE;
			liveSurface = HASWELL_SPRITE_B_SURFACE_LIVE;
			break;
		case INTEL_PIPE_C:
			control = HASWELL_SPRITE_C_CONTROL;
			keyValue = HASWELL_SPRITE_C_KEYVAL;
			keyMask = HASWELL_SPRITE_C_KEYMSK;
			keyMax = HASWELL_SPRITE_C_KEYMAX;
			surface = HASWELL_SPRITE_C_SURFACE;
			liveSurface = HASWELL_SPRITE_C_SURFACE_LIVE;
			break;
		default:
			return B_NOT_SUPPORTED;
	}

	uint32 stagedBefore = read32(surface);
	uint32 liveBefore = read32(liveSurface);
	uint32 controlBefore = read32(control);
	if (!haswell_sprite_live_surface_matches_owner(stagedBefore,
			record.buffer_offset)
		|| !haswell_sprite_live_surface_matches_owner(liveBefore,
			record.buffer_offset)) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_BUSY;
	}

	if (!pipeEnabled) {
		// The pipe is already shut down, so no further latch point can be
		// relied upon. Release only on the stronger quiescence proof: plane
		// enable clear and both first-stage and live surface addresses zero.
		if ((controlBefore & HASWELL_SPRITE_ENABLE) != 0
			|| stagedBefore != 0 || liveBefore != 0) {
			haswell_overlay_pipe_pin(record, pipeIndex, token);
			return B_BUSY;
		}
		if (record.state == HASWELL_OVERLAY_PIPE_ACTIVE) {
			if (!haswell_overlay_pipe_begin_retirement(record,
					pipeIndex, token))
				return B_BAD_DATA;
		} else {
			record.retired_surface = record.buffer_offset;
			record.pending_surface = 0;
			record.state = HASWELL_OVERLAY_PIPE_RETIRING;
		}
		haswell_overlay_pipe_record previousRecord = record;
		if (!haswell_overlay_pipe_complete_retirement(record, pipeIndex,
				token, stagedBefore, liveBefore)) {
			haswell_overlay_pipe_pin(record, pipeIndex, token);
			return B_BAD_DATA;
		}
		status = intel_unpin_display_allocation(previousRecord.buffer_base);
		if (status != B_OK) {
			record = previousRecord;
			record.state = HASWELL_OVERLAY_PIPE_PINNED;
			return status;
		}
		return B_OK;
	}

	if (record.state == HASWELL_OVERLAY_PIPE_ACTIVE) {
		if (!haswell_overlay_pipe_begin_retirement(record, pipeIndex, token))
			return B_BAD_DATA;
	} else if (record.state == HASWELL_OVERLAY_PIPE_PINNED) {
		// A pinned transaction may be retried only after both addresses have
		// been proved either zero or equal to this record's allocation.
		record.retired_surface = record.buffer_offset;
		record.pending_surface = 0;
		record.state = HASWELL_OVERLAY_PIPE_RETIRING;
	}

	if ((read32(control) & HASWELL_SPRITE_ENABLE) != 0
		|| stagedBefore != 0 || liveBefore != 0) {
		write32(keyValue, 0);
		write32(keyMask, 0);
		write32(keyMax, 0);
		write32(control, 0);
		write32(surface, 0);
		(void)read32(surface);

		status = drain_pending_vblank_notifications(pipeIndex);
		if (status == B_OK)
			status = wait_for_pipe_vblank(pipeIndex);
		if (status != B_OK) {
			haswell_overlay_pipe_pin(record, pipeIndex, token);
			return status;
		}
	}

	uint32 stagedAfter = read32(surface);
	uint32 liveAfter = read32(liveSurface);
	if ((read32(control) & HASWELL_SPRITE_ENABLE) != 0
		|| stagedAfter != 0 || liveAfter != 0) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_ERROR;
	}

	haswell_overlay_pipe_record previousRecord = record;
	if (!haswell_overlay_pipe_complete_retirement(record, pipeIndex, token,
			stagedAfter, liveAfter)) {
		haswell_overlay_pipe_pin(record, pipeIndex, token);
		return B_BAD_DATA;
	}
	status = intel_unpin_display_allocation(previousRecord.buffer_base);
	if (status != B_OK) {
		record = previousRecord;
		record.state = HASWELL_OVERLAY_PIPE_PINNED;
		return status;
	}
	return B_OK;
}


status_t
intel_haswell_sprite_retire(void)
{
	// The overlay object owns this allocation. Mode changes and accelerant
	// teardown may stop scanout, but must not free a client-owned buffer.
	return haswell_sprite_disable();
}


status_t
intel_haswell_sprite_hide(void)
{
	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;
	return haswell_sprite_disable();
}
