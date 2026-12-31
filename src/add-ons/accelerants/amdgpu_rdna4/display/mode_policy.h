/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable EDID detailed-timing filter and display-mode ordering.
 */
#ifndef HAIKU_AMDGPU_RDNA4_MODE_POLICY_H
#define HAIKU_AMDGPU_RDNA4_MODE_POLICY_H

#include "../dp21/edid_parser.h"

namespace amdgpu_rdna4 {

struct DisplayModeConstraints {
	uint32_t maxPixelClockKHz;
	uint16_t maxHorizontalActive;
	uint16_t maxVerticalActive;
	uint32_t minRefreshMilliHz;
	uint32_t maxRefreshMilliHz;
	bool allowInterlaced;
};

struct DisplayMode {
	EdidDetailedTiming timing;
	uint32_t refreshMilliHz;
};

struct DisplayModeList {
	size_t count;
	DisplayMode modes[kEdidMaxDetailedTimings];
};

enum class ModePolicyStatus : uint8_t {
	Ok,
	InvalidArgument,
	NoUsableModes
};

// Zero numeric limits mean unrestricted. Preferred timings sort first,
// followed by greater pixel area and then higher refresh rate.
ModePolicyStatus SelectDisplayModes(const EdidInfo& edid,
	const DisplayModeConstraints& constraints, DisplayModeList* modes);

} // namespace amdgpu_rdna4

#endif
