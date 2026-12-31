/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable HDMI FRL link-selection helpers for the RDNA4/DCN401 driver.
 * These helpers do not program SCDC or the display PHY.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HDMI_FRL_LINK_H
#define HAIKU_AMDGPU_RDNA4_HDMI_FRL_LINK_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

struct FrlConfig {
	uint8_t laneCount;
	uint8_t laneRateGbps;
};

struct FrlCapabilities {
	uint8_t maxLaneCount;
	uint8_t maxLaneRateGbps;
	bool supported;
};

enum class FrlStatus : uint8_t {
	Ok,
	Unsupported,
	InvalidArgument,
	InsufficientBandwidth
};

// Returns the line-coded capacity before FEC and FRL packet overhead.
// requiredPayloadBps passed to SelectFrlConfig must already include
// implementation-specific FEC, packetization, audio and safety margins.
bool GetFrlLineCodedCapacity(const FrlConfig& config,
	uint64_t* capacityBps);

// Selects the least demanding standardized FRL configuration that meets
// the caller's pre-budgeted requiredPayloadBps and sink/source limits.
FrlStatus SelectFrlConfig(const FrlCapabilities& source,
	const FrlCapabilities& sink, uint64_t requiredPayloadBps,
	FrlConfig* selected);

} // namespace amdgpu_rdna4

#endif // HAIKU_AMDGPU_RDNA4_HDMI_FRL_LINK_H
