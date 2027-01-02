#include "hdmi_forum_caps.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kCtaVendorSpecificTag = 3;
static const uint8_t kHdmiForumOui0 = 0xd8;
static const uint8_t kHdmiForumOui1 = 0x5d;
static const uint8_t kHdmiForumOui2 = 0xc4;
static const uint8_t kScdcPresent = 1 << 7;
static const uint8_t kMaxFrlRateMask = 0xf0;
static const uint8_t kMaxFrlRateShift = 4;

static bool
DecodeFrlRate(uint8_t code, HdmiForumCapabilities& caps)
{
	switch (code) {
		case 0:
			return true;
		case 1:
			caps.maxLaneCount = 3;
			caps.maxLaneRateGbps = 3;
			caps.frlSupported = true;
			return true;
		case 2:
			caps.maxLaneCount = 3;
			caps.maxLaneRateGbps = 6;
			caps.frlSupported = true;
			break;
		case 3:
			caps.maxLaneCount = 4;
			caps.maxLaneRateGbps = 6;
			caps.frlSupported = true;
			break;
		case 4:
			caps.maxLaneCount = 4;
			caps.maxLaneRateGbps = 8;
			caps.frlSupported = true;
			break;
		case 5:
			caps.maxLaneCount = 4;
			caps.maxLaneRateGbps = 10;
			caps.frlSupported = true;
			break;
		case 6:
		case 7:
		case 8:
		case 9:
			// Code 6 is FRL12. Codes 7-9 describe newer 16/20/24
			// Gbit/s links; this driver intentionally caps at FRL12.
			caps.maxLaneCount = 4;
			caps.maxLaneRateGbps = 12;
			caps.frlSupported = true;
			return true;
		default:
			return false;
	}

	return true;
}

} // anonymous namespace


HdmiForumStatus
ParseHdmiForumVsdb(const uint8_t* block, size_t availableBytes,
	HdmiForumCapabilities* capabilities)
{
	if (block == nullptr || capabilities == nullptr || availableBytes == 0)
		return HdmiForumStatus::InvalidArgument;

	HdmiForumCapabilities decoded = {};

	const uint8_t tag = block[0] >> 5;
	const size_t payloadLength = block[0] & 0x1f;
	if (tag != kCtaVendorSpecificTag)
		return HdmiForumStatus::NotForumVsdb;

	if (payloadLength > availableBytes - 1 || payloadLength < 7)
		return HdmiForumStatus::TruncatedBlock;

	if (block[1] != kHdmiForumOui0 || block[2] != kHdmiForumOui1
		|| block[3] != kHdmiForumOui2) {
		return HdmiForumStatus::NotForumVsdb;
	}

	// CTA data-block offsets include the tag/length byte. These offsets
	// match the upstream DRM HDMI Forum VSDB parser.
	decoded.maxTmdsCharacterRateKHz = (uint32_t)block[5] * 5000;
	decoded.scdcPresent = (block[6] & kScdcPresent) != 0;

	const uint8_t frlCode = (block[7] & kMaxFrlRateMask)
		>> kMaxFrlRateShift;
	const bool validFrlCode = DecodeFrlRate(frlCode, decoded);

	*capabilities = decoded;
	return validFrlCode ? HdmiForumStatus::Ok
		: HdmiForumStatus::UnsupportedFrlRateCode;
}

} // namespace amdgpu_rdna4
