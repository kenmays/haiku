/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * E-EDID extension decoder regression tests.
 */

#include <stdio.h>
#include <string.h>

#include <edid.h>


static int
fail(const char* message)
{
	fprintf(stderr, "EDID test failed: %s\n", message);
	return 1;
}


int
main()
{
	edid1_raw raw[EDID1_MAX_EXTENSION_BLOCKS + 1];
	memset(raw, 0, sizeof(raw));

	raw[0].version.version = 1;
	raw[0].version.revision = 4;
	raw[0].num_sections = 3;

	// CTA extension with one video data block and one detailed timing.
	uint8* cta1 = (uint8*)&raw[1];
	cta1[0] = 0x02;
	cta1[1] = 0x03;
	cta1[2] = 8;
	cta1[3] = 0x11; // One native DTD and YCbCr 4:2:2 support.
	cta1[4] = 0x41; // Video data block, one byte payload.
	cta1[5] = 16;
	cta1[8] = 0x01; // Non-zero pixel clock: one DTD is present.

	// CTA offset zero means no DTD area; the data-block collection extends
	// through byte 126 and must still be decoded.
	uint8* cta2 = (uint8*)&raw[2];
	cta2[0] = 0x02;
	cta2[1] = 0x03;
	cta2[2] = 0;
	cta2[3] = 0x10; // YCbCr 4:2:2 supported.
	cta2[4] = 0x41;
	cta2[5] = 31;

	// A DisplayID extension contributes its header metadata.
	uint8* displayID = (uint8*)&raw[3];
	displayID[0] = 0x70;
	displayID[1] = 0x20;
	displayID[2] = 2;
	displayID[4] = 2;

	edid1_info decoded;
	edid_decode_extended(&decoded, raw, EDID1_MAX_EXTENSION_BLOCKS);
	if (decoded.cta_block.num_data_blocks != 2)
		return fail("CTA data blocks were not merged across extensions");
	if (decoded.cta_block.num_native_detailed != 1)
		return fail("CTA native detailed timing count was not merged");
	if (!decoded.cta_block.ycbcr422_supported)
		return fail("CTA flags were not merged");
	if (decoded.cta_block.num_video_identification_codes != 2
		|| decoded.cta_block.video_identification_codes[0] != 16
		|| decoded.cta_block.video_identification_codes[1] != 31) {
		return fail("CTA Short Video Descriptors were not decoded across extensions");
	}
	if (decoded.cta_block.num_detailed_timings != 1)
		return fail("CTA detailed timing was not decoded");
	if (decoded.displayid_block.tag != 0x70
		|| decoded.displayid_block.version != 0x20
		|| decoded.displayid_block.extension_count != 2
		|| decoded.displayid_block.payload_length != 2) {
		return fail("DisplayID extension metadata was not decoded");
	}

	// The compatibility API must remain base-block-only.
	edid_decode(&decoded, raw);
	if (decoded.cta_block.num_data_blocks != 0
		|| decoded.displayid_block.tag != 0) {
		return fail("legacy decoder unexpectedly walked extension blocks");
	}

	// Malformed CTA offsets must be ignored without reading a DTD or
	// publishing partial data-block records.
	memset(&raw[1], 0, sizeof(raw[1]));
	cta1 = (uint8*)&raw[1];
	cta1[0] = 0x02;
	cta1[1] = 0x03;
	cta1[2] = 2;
	edid_decode_extended(&decoded, raw, 1);
	if (decoded.cta_block.num_data_blocks != 0
		|| decoded.cta_block.num_detailed_timings != 0) {
		return fail("malformed CTA offset was not rejected");
	}

	// A data block whose declared payload crosses the collection boundary
	// must not be copied into the decoded structure.
	memset(&raw[1], 0, sizeof(raw[1]));
	cta1 = (uint8*)&raw[1];
	cta1[0] = 0x02;
	cta1[1] = 0x03;
	cta1[2] = 7;
	cta1[4] = 0x43; // Video data block with three payload bytes.
	cta1[5] = 16;
	cta1[6] = 31;
	edid_decode_extended(&decoded, raw, 1);
	if (decoded.cta_block.num_data_blocks != 0)
		return fail("truncated CTA data block was accepted");

	// The public decoded structure has a fixed eight-record capacity. More
	// source blocks must be bounded without overwriting adjacent fields.
	memset(&raw[1], 0, sizeof(raw[1]));
	cta1 = (uint8*)&raw[1];
	cta1[0] = 0x02;
	cta1[1] = 0x03;
	cta1[2] = 24;
	for (int i = 0; i < 9; i++) {
		cta1[4 + i * 2] = 0x41;
		cta1[5 + i * 2] = (uint8)i;
	}
	edid_decode_extended(&decoded, raw, 1);
	if (decoded.cta_block.num_data_blocks != 8)
		return fail("CTA data-block destination capacity was not enforced");

	// DisplayID payload lengths that overlap the checksum byte are invalid.
	memset(&raw[1], 0, sizeof(raw[1]));
	uint8* malformedDisplayID = (uint8*)&raw[1];
	malformedDisplayID[0] = 0x70;
	malformedDisplayID[2] = 123;
	edid_decode_extended(&decoded, raw, 1);
	if (decoded.displayid_block.tag != 0)
		return fail("out-of-bounds DisplayID payload length was accepted");

	printf("E-EDID extension decoder tests passed\n");
	return 0;
}
