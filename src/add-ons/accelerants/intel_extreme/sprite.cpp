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
 * The caller must hold shared_info->accelerant_lock.  The vblank semaphore
 * is shared rather than per-pipe, so this implementation deliberately
 * requires one unambiguous, active A/B/C display route.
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

	// The shared retrace semaphore does not identify its source pipe. Require
	// this to be the only enabled display pipe so a semaphore wake cannot be
	// mistaken for the selected pipe's latch event.
	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		Pipe* candidate = gInfo->pipes[i];
		if (candidate != NULL && candidate != pipe
			&& candidate->IsEnabled()) {
			return B_BUSY;
		}
	}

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

	// Multiple connectors may be mirrored from one pipe in the general
	// display code. Until per-pipe retrace tracking exists, require exactly
	// one connected owner and one enabled pipe.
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
drain_pending_vblank_notifications(void)
{
	while (true) {
		status_t status = acquire_sem_etc(gInfo->shared_info->vblank_sem, 1,
			B_RELATIVE_TIMEOUT, 0);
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

	// Publish ownership metadata before programming the surface address.
	// If anything fails after the MMIO sequence begins, retirement can still
	// identify and pin the exact allocation that hardware may be fetching.
	sharedInfo.haswell_sprite_pipe = selectedPipe;
	sharedInfo.haswell_sprite_buffer_base = sprite->buffer_base;
	sharedInfo.haswell_sprite_buffer_offset = sprite->buffer_offset;
	sharedInfo.haswell_sprite_buffer_size = sprite->allocation_size;
	sharedInfo.haswell_sprite_stride = layout.stride;

	for (uint32 i = 0; i < program.writeCount; i++)
		write32(program.writes[i].reg, program.writes[i].value);
	(void)read32(program.postingReadRegister);
	status = drain_pending_vblank_notifications();
	if (status != B_OK) {
		sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
		return status;
	}

	status = wait_for_vblank();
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
		status = drain_pending_vblank_notifications();
		if (status != B_OK) {
			sharedInfo.haswell_sprite_state = HASWELL_SPRITE_PINNED;
			return status;
		}

		status = wait_for_vblank();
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

	sharedInfo.haswell_sprite_buffer_base = 0;
	sharedInfo.haswell_sprite_buffer_offset = 0;
	sharedInfo.haswell_sprite_buffer_size = 0;
	sharedInfo.haswell_sprite_stride = 0;
	sharedInfo.haswell_sprite_pipe = INTEL_PIPE_ANY;
	sharedInfo.haswell_sprite_state = HASWELL_SPRITE_DISABLED;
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
