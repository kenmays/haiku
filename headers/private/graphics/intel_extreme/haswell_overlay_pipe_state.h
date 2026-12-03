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
haswell_overlay_make_pipe_token(uint32 generation, uint32 pipe)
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
