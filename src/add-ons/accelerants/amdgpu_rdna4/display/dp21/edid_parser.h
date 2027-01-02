/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable E-EDID detailed timing and CTA video data parser.
 */
#ifndef HAIKU_AMDGPU_RDNA4_EDID_PARSER_H
#define HAIKU_AMDGPU_RDNA4_EDID_PARSER_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const size_t kEdidBlockSize = 128;
static const size_t kEdidMaxDetailedTimings = 64;
static const size_t kEdidMaxVideoCodes = 128;

struct EdidDetailedTiming {
	uint32_t pixelClockKHz;
	uint16_t horizontalActive;
	uint16_t horizontalBlanking;
	uint16_t horizontalSyncOffset;
	uint16_t horizontalSyncWidth;
	uint16_t verticalActive;
	uint16_t verticalBlanking;
	uint16_t verticalSyncOffset;
	uint16_t verticalSyncWidth;
	uint8_t flags;
	bool preferred;
	bool interlaced;
};

struct EdidVideoCode {
	uint8_t vic;
	bool native;
};

struct EdidInfo {
	uint8_t version;
	uint8_t revision;
	uint8_t extensionCount;
	size_t detailedTimingCount;
	size_t videoCodeCount;
	EdidDetailedTiming detailedTimings[kEdidMaxDetailedTimings];
	EdidVideoCode videoCodes[kEdidMaxVideoCodes];
};

enum class EdidParseStatus : uint8_t {
	Ok,
	InvalidArgument,
	BadHeader,
	Truncated,
	BadChecksum,
	InvalidCtaOffset,
	TooManyModes
};

// Parses the base block and the number of extension blocks declared by it.
// The caller must supply at least (extensionCount + 1) complete 128-byte
// blocks. Unknown extension types are ignored after checksum validation.
EdidParseStatus ParseEdid(const uint8_t* data, size_t length,
	EdidInfo* info);

} // namespace amdgpu_rdna4

#endif
