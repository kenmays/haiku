#include "../display/hdmi/hdmi_forum_caps.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	HdmiForumCapabilities caps = {};

	// CTA vendor-specific block: payload length 7, HDMI Forum OUI,
	// version, max TMDS, SCDC, and FRL maximum-rate code.
	const uint8_t frl12[] = {
		(uint8_t)((3 << 5) | 7), 0xd8, 0x5d, 0xc4,
		1, 120, 0x80, 0x60
	};
	assert(ParseHdmiForumVsdb(frl12, sizeof(frl12), &caps)
		== HdmiForumStatus::Ok);
	assert(caps.frlSupported);
	assert(caps.maxLaneCount == 4);
	assert(caps.maxLaneRateGbps == 12);
	assert(caps.maxTmdsCharacterRateKHz == 600000);
	assert(caps.scdcPresent);

	// FRL3: three lanes at 3 Gbit/s.
	const uint8_t frl3[] = {
		(uint8_t)((3 << 5) | 7), 0xd8, 0x5d, 0xc4,
		1, 60, 0, 0x10
	};
	assert(ParseHdmiForumVsdb(frl3, sizeof(frl3), &caps)
		== HdmiForumStatus::Ok);
	assert(caps.frlSupported && caps.maxLaneCount == 3
		&& caps.maxLaneRateGbps == 3);
	assert(!caps.scdcPresent);

	// Newer sink rate codes are safely capped to the driver's FRL12 limit.
	const uint8_t newerRate[] = {
		(uint8_t)((3 << 5) | 7), 0xd8, 0x5d, 0xc4,
		1, 120, 0x80, 0x90
	};
	assert(ParseHdmiForumVsdb(newerRate, sizeof(newerRate), &caps)
		== HdmiForumStatus::Ok);
	assert(caps.maxLaneRateGbps == 12);

	const uint8_t wrongOui[] = {
		(uint8_t)((3 << 5) | 7), 0x03, 0x0c, 0x00,
		1, 120, 0x80, 0x60
	};
	assert(ParseHdmiForumVsdb(wrongOui, sizeof(wrongOui), &caps)
		== HdmiForumStatus::NotForumVsdb);

	assert(ParseHdmiForumVsdb(frl12, sizeof(frl12) - 1, &caps)
		== HdmiForumStatus::TruncatedBlock);
	const uint8_t reservedRate[] = {
		(uint8_t)((3 << 5) | 7), 0xd8, 0x5d, 0xc4,
		1, 120, 0x80, 0xa0
	};
	assert(ParseHdmiForumVsdb(reservedRate, sizeof(reservedRate), &caps)
		== HdmiForumStatus::UnsupportedFrlRateCode);
	assert(!caps.frlSupported);

	assert(ParseHdmiForumVsdb(frl12, sizeof(frl12), nullptr)
		== HdmiForumStatus::InvalidArgument);

	return 0;
}
