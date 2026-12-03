/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_OVERLAY_PIPE_STATE_H
#define HASWELL_OVERLAY_PIPE_STATE_H

#include <SupportDefs.h>

// This record is deliberately independent of the legacy global overlay
// owner. The public extension remains disabled until all per-pipe operations
// and retirement paths are implemented.
enum haswell_overlay_pipe_state {
	HASWELL_OVERLAY_PIPE_FREE = 0,
	HASWELL_OVERLAY_PIPE_ALLOCATED,
	HASWELL_OVERLAY_PIPE_BUFFER_BOUND,
	HASWELL_OVERLAY_PIPE_PROGRAMMING,
	HASWELL_OVERLAY_PIPE_ACTIVE,
	HASWELL_OVERLAY_PIPE_RETIRING,
	HASWELL_OVERLAY_PIPE_PINNED
};

struct haswell_overlay_pipe_record {
	uint64 token;
	uint64 generation;
	uint32 pipe;
	uint32 state;
	uint32 reserved;
	addr_t buffer_base;
	uint32 buffer_offset;
	uint32 buffer_size;
	uint32 stride;
	uint32 pending_surface;
	uint32 retired_surface;
};

// Token layout: generation[63:8], pipe[7:4], fixed tag[3:0].
// The 56-bit generation makes accidental stale-token reuse impractical.
static const uint64 HASWELL_OVERLAY_TOKEN_GENERATION_MASK
	= 0x00ffffffffffffffULL;
static const uint64 HASWELL_OVERLAY_TOKEN_TAG = 0x0d;

inline uint64
haswell_overlay_make_pipe_token(uint64 generation, uint32 pipe)
{
	if (generation == 0 || pipe < 1 || pipe > 3)
		return 0;
	return (generation << 8) | ((uint64)pipe << 4)
		| HASWELL_OVERLAY_TOKEN_TAG;
}

inline bool
haswell_overlay_allocate_pipe_token(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64& token)
{
	if (pipe < 1 || pipe > 3 || record.state != HASWELL_OVERLAY_PIPE_FREE)
		return false;

	uint64 generation = (record.generation + 1)
		& HASWELL_OVERLAY_TOKEN_GENERATION_MASK;
	if (generation == 0)
		generation = 1;
	uint64 candidate = haswell_overlay_make_pipe_token(generation, pipe);
	if (candidate == 0)
		return false;

	record.generation = generation;
	record.pipe = pipe;
	record.token = candidate;
	record.state = HASWELL_OVERLAY_PIPE_ALLOCATED;
	record.buffer_base = 0;
	record.buffer_offset = 0;
	record.buffer_size = 0;
	record.stride = 0;
	record.pending_surface = 0;
	record.retired_surface = 0;
	token = candidate;
	return true;
}

inline bool
haswell_overlay_validate_pipe_token(const haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	return token != 0 && pipe >= 1 && pipe <= 3
		&& record.pipe == pipe && record.token == token
		&& record.generation == (token >> 8)
		&& ((token >> 4) & 0x0f) == pipe
		&& (token & 0x0f) == HASWELL_OVERLAY_TOKEN_TAG
		&& record.state != HASWELL_OVERLAY_PIPE_FREE;
}


/*
 * Bind a caller-owned graphics allocation to a reserved pipe token. This
 * creates one shared lifetime reference. It does not arm the sprite plane;
 * only the pipe-qualified configure path may transition BUFFER_BOUND to
 * ACTIVE after validated register programming.
 */
inline bool
haswell_overlay_pipe_bind_buffer(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token, addr_t bufferBase, uint32 bufferOffset,
	uint32 bufferSize, uint32 stride)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_ALLOCATED
		|| bufferBase == 0 || bufferSize == 0 || stride == 0)
		return false;

	record.buffer_base = bufferBase;
	record.buffer_offset = bufferOffset;
	record.buffer_size = bufferSize;
	record.stride = stride;
	record.pending_surface = 0;
	record.retired_surface = 0;
	record.state = HASWELL_OVERLAY_PIPE_BUFFER_BOUND;
	return true;
}


/*
 * BUFFER_BOUND is the only state that can be detached without a hardware
 * retirement wait: by invariant, it has never been programmed into SPR_SURF.
 */
inline bool
haswell_overlay_pipe_unbind_buffer(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_BUFFER_BOUND
		|| record.pending_surface != 0)
		return false;

	record.buffer_base = 0;
	record.buffer_offset = 0;
	record.buffer_size = 0;
	record.stride = 0;
	record.retired_surface = 0;
	record.state = HASWELL_OVERLAY_PIPE_ALLOCATED;
	return true;
}


/*
 * Move a bound allocation into the programming phase before the first
 * sprite-register write. The pending surface is the aperture-relative
 * address that will be written to SPR_SURF.
 */
inline bool
haswell_overlay_pipe_begin_programming(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_BUFFER_BOUND
		|| record.buffer_base == 0 || record.buffer_size == 0
		|| record.pending_surface != 0)
		return false;

	record.pending_surface = record.buffer_offset;
	record.state = HASWELL_OVERLAY_PIPE_PROGRAMMING;
	return true;
}


/*
 * Publish ACTIVE only after the caller has read back the staged and live
 * surface registers and proved both identify the requested allocation.
 */
inline bool
haswell_overlay_pipe_publish_active(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token, uint32 stagedSurface, uint32 liveSurface)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_PROGRAMMING
		|| record.pending_surface == 0
		|| stagedSurface != record.pending_surface
		|| liveSurface != record.pending_surface)
		return false;

	record.pending_surface = 0;
	record.state = HASWELL_OVERLAY_PIPE_ACTIVE;
	return true;
}


/* Mark retirement before arming a disable update at vblank. */
inline bool
haswell_overlay_pipe_begin_retirement(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_ACTIVE
		|| record.buffer_base == 0 || record.buffer_size == 0)
		return false;

	record.retired_surface = record.buffer_offset;
	record.pending_surface = 0;
	record.state = HASWELL_OVERLAY_PIPE_RETIRING;
	return true;
}


/*
 * Drop this pipe's buffer reference only after staged and live SPR_SURF are
 * both zero. A different pipe may continue referencing the same allocation.
 */
inline bool
haswell_overlay_pipe_complete_retirement(
	haswell_overlay_pipe_record& record, uint32 pipe, uint64 token,
	uint32 stagedSurface, uint32 liveSurface)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token)
		|| record.state != HASWELL_OVERLAY_PIPE_RETIRING
		|| stagedSurface != 0 || liveSurface != 0)
		return false;

	record.buffer_base = 0;
	record.buffer_offset = 0;
	record.buffer_size = 0;
	record.stride = 0;
	record.pending_surface = 0;
	record.retired_surface = 0;
	record.state = HASWELL_OVERLAY_PIPE_ALLOCATED;
	return true;
}


/* Preserve all references when a hardware fetch/latch result is uncertain. */
inline bool
haswell_overlay_pipe_pin(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token))
		return false;

	record.state = HASWELL_OVERLAY_PIPE_PINNED;
	return true;
}


/*
 * A buffer release checks all three shared records while holding
 * accelerant_lock. Each matching record is one independent pipe reference.
 */
inline bool
haswell_overlay_buffer_has_pipe_references(
	const haswell_overlay_pipe_record records[3], addr_t bufferBase)
{
	if (bufferBase == 0)
		return false;

	for (uint32 i = 0; i < 3; i++) {
		if (records[i].state != HASWELL_OVERLAY_PIPE_FREE
			&& records[i].buffer_base == bufferBase)
			return true;
	}
	return false;
}

// Invalidate only after the caller has proved that the pipe no longer fetches
// the allocation. Keep generation so stale tokens cannot become valid again.
inline bool
haswell_overlay_invalidate_pipe_token(haswell_overlay_pipe_record& record,
	uint32 pipe, uint64 token)
{
	if (!haswell_overlay_validate_pipe_token(record, pipe, token))
		return false;

	record.token = 0;
	record.pipe = 0;
	record.state = HASWELL_OVERLAY_PIPE_FREE;
	record.buffer_base = 0;
	record.buffer_offset = 0;
	record.buffer_size = 0;
	record.stride = 0;
	record.pending_surface = 0;
	record.retired_surface = 0;
	return true;
}

#endif // HASWELL_OVERLAY_PIPE_STATE_H
