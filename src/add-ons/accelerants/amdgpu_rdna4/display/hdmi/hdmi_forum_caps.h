/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * HDMI Forum VSDB capability decoding for the RDNA4 display driver.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HDMI_FORUM_CAPS_H
#define HAIKU_AMDGPU_RDNA4_HDMI_FORUM_CAPS_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

struct HdmiForumCapabilities {
	uint8_t maxLaneCount;
	uint8_t maxLaneRateGbps;
	uint32_t maxTmdsCharacterRateKHz;
	bool scdcPresent;
	bool frlSupported;
};

enum class HdmiForumStatus : uint8_t {
	Ok,
	InvalidArgument,
	NotForumVsdb,
	TruncatedBlock,
	UnsupportedFrlRateCode
};

// block points to the complete CTA Vendor-Specific Data Block, including
// its tag/length header. The parser never reads beyond availableBytes.
// It recognizes the HDMI Forum OUI D8:5D:C4 and caps newer FRL sink rates
// at the driver's current FRL12 maximum.
HdmiForumStatus ParseHdmiForumVsdb(const uint8_t* block,
	size_t availableBytes, HdmiForumCapabilities* capabilities);

} // namespace amdgpu_rdna4

#endif
