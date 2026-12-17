/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Haswell BCS register and fence-sequence helpers.
 */

#ifndef INTEL_HASWELL_BCS_H
#define INTEL_HASWELL_BCS_H

#include <stdint.h>

// Haswell Volume 6: BCS ring interface; Volume 2c: BCS control/status.
#define INTEL_HASWELL_BCS_RING_BASE		0x22030
#define INTEL_HASWELL_BCS_HWSTAM			0x22098
#define INTEL_HASWELL_BCS_MI_MODE			0x2209c
#define INTEL_HASWELL_BCS_IMR				0x220a8
#define INTEL_HASWELL_BCS_EIR				0x220b0
#define INTEL_HASWELL_BCS_EMR				0x220b4
#define INTEL_HASWELL_BCS_ESR				0x220b8
#define INTEL_HASWELL_BCS_INSTPM			0x220c0

#define INTEL_HASWELL_BCS_INSTPM_MEMORY_SYNC_ENABLE (1u << 6)
#define INTEL_HASWELL_BCS_INSTPM_SYNC_FLUSH_ENABLE (1u << 5)
#define INTEL_HASWELL_BCS_INSTPM_SYNC_FLUSH_MASKED_VALUE \
	((INTEL_HASWELL_BCS_INSTPM_MEMORY_SYNC_ENABLE << 16) \
		| (INTEL_HASWELL_BCS_INSTPM_SYNC_FLUSH_ENABLE << 16) \
		| INTEL_HASWELL_BCS_INSTPM_MEMORY_SYNC_ENABLE \
		| INTEL_HASWELL_BCS_INSTPM_SYNC_FLUSH_ENABLE)

// BCS_INSTPM bits 31:16 are per-bit write masks. Both bit 6 and bit 5
// must be explicitly masked and set for each synchronizing flush request.
static inline uint32_t
intel_haswell_bcs_sync_flush_value()
{
	return INTEL_HASWELL_BCS_INSTPM_SYNC_FLUSH_MASKED_VALUE;
}

// Zero is reserved for Haiku's synchronous/no-work token. Keep asynchronous
// sequence numbers nonzero; comparison is valid while outstanding distance
// stays below 2^31, as required for signed-difference wrap-safe ordering.
static inline uint32_t
intel_haswell_bcs_next_sequence(uint32_t current)
{
	uint32_t next = current + 1;
	return next == 0 ? 1 : next;
}

static inline bool
intel_haswell_bcs_sequence_reached(uint32_t completed, uint32_t target)
{
	return (int32_t)(completed - target) >= 0;
}

#endif // INTEL_HASWELL_BCS_H
