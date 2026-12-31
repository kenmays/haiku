#include "../display/dp21/edid_parser.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

static void
SetChecksum(uint8_t* block)
{
	uint8_t sum = 0;
	for (size_t i = 0; i < 127; ++i)
		sum += block[i];
	block[127] = (uint8_t)(0 - sum);
}


static void
Make1080pTiming(uint8_t* dtd)
{
	memset(dtd, 0, 18);
	dtd[0] = 0x02;
	dtd[1] = 0x3a; // 148.50 MHz
	dtd[2] = 0x80; // 1920 active low
	dtd[3] = 0x18; // 280 blanking low
	dtd[4] = 0x71;
	dtd[5] = 0x38; // 1080 active low
	dtd[6] = 0x2d; // 45 blanking low
	dtd[7] = 0x40;
	dtd[8] = 0x58; // H sync offset
	dtd[9] = 0x2c; // H sync width
	dtd[10] = 0x45; // V sync offset/width
	dtd[17] = 0x1e;
}


int
main()
{
	uint8_t edid[256] = {};
	const uint8_t header[8] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
	memcpy(edid, header, sizeof(header));
	edid[18] = 1;
	edid[19] = 4;
	edid[24] = 0x02; // preferred timing flag
	edid[126] = 1;
	Make1080pTiming(edid + 54);
	SetChecksum(edid);

	uint8_t* cta = edid + 128;
	cta[0] = 0x02;
	cta[1] = 3;
	cta[2] = 8;
	cta[3] = 1;
	cta[4] = (2 << 5) | 2; // Video Data Block, two SVDs
	cta[5] = 0x80 | 16; // native 1080p60 VIC
	cta[6] = 4;
	Make1080pTiming(cta + 8);
	SetChecksum(cta);

	EdidInfo info = {};
	assert(ParseEdid(edid, sizeof(edid), &info) == EdidParseStatus::Ok);
	assert(info.version == 1 && info.revision == 4);
	assert(info.extensionCount == 1);
	assert(info.detailedTimingCount == 1); // CTA DTD deduplicated
	assert(info.detailedTimings[0].pixelClockKHz == 148500);
	assert(info.detailedTimings[0].horizontalActive == 1920);
	assert(info.detailedTimings[0].verticalActive == 1080);
	assert(info.detailedTimings[0].preferred);
	assert(info.videoCodeCount == 2);
	assert(info.videoCodes[0].vic == 16 && info.videoCodes[0].native);
	assert(info.videoCodes[1].vic == 4);

	assert(ParseEdid(edid, 128, &info) == EdidParseStatus::Truncated);

	uint8_t invalid[256];
	memcpy(invalid, edid, sizeof(invalid));
	invalid[0] = 0x12;
	assert(ParseEdid(invalid, sizeof(invalid), &info)
		== EdidParseStatus::BadHeader);

	memcpy(invalid, edid, sizeof(invalid));
	invalid[128 + 5] ^= 1;
	assert(ParseEdid(invalid, sizeof(invalid), &info)
		== EdidParseStatus::BadChecksum);

	memcpy(invalid, edid, sizeof(invalid));
	invalid[128 + 2] = 3;
	SetChecksum(invalid + 128);
	assert(ParseEdid(invalid, sizeof(invalid), &info)
		== EdidParseStatus::InvalidCtaOffset);

	assert(ParseEdid(edid, sizeof(edid), nullptr)
		== EdidParseStatus::InvalidArgument);
	return 0;
}
