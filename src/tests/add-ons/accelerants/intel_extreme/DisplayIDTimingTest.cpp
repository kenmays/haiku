/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#include "edid.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static void
write_le16(uint8* data, uint16 value)
{
	data[0] = value & 0xff;
	data[1] = value >> 8;
}


static void
make_displayid_extension(uint8* extension, bool interlaced,
	bool positiveHSync, bool positiveVSync, bool malformed = false)
{
	memset(extension, 0, 128);
	extension[0] = 0x70;
	extension[1] = 0x12; // DisplayID 1.3
	extension[2] = malformed ? 21 : 23;
	extension[3] = 0; // DisplayID product type
	extension[4] = 0; // no additional DisplayID extension blocks

	uint8* block = &extension[5];
	block[0] = 0x03; // Type I detailed timing
	block[1] = 0x01; // Type I block revision 1
	block[2] = malformed ? 21 : 20;

	uint8* timing = &block[3];
	uint32 pixelClock = 14849; // 148.50 MHz, encoded as value minus one
	timing[0] = pixelClock & 0xff;
	timing[1] = (pixelClock >> 8) & 0xff;
	timing[2] = (pixelClock >> 16) & 0xff;
	timing[3] = interlaced ? 0x90 : 0x80; // preferred; optional interlace

	write_le16(&timing[4], 1919); // 1920 active
	write_le16(&timing[6], 279); // 280 blank
	write_le16(&timing[8], 87 | (positiveHSync ? 0x8000 : 0));
	write_le16(&timing[10], 43); // 44 sync width
	write_le16(&timing[12], 1079); // 1080 active
	write_le16(&timing[14], 44); // 45 blank
	write_le16(&timing[16], 3 | (positiveVSync ? 0x8000 : 0));
	write_le16(&timing[18], 4); // 5 sync width

	uint8 checksum = 0;
	for (uint32 i = 0; i < 127; i++)
		checksum += extension[i];
	extension[127] = (uint8)(0 - checksum);
}


int
main()
{
	uint8* bytes = (uint8*)calloc(4, 128);
	if (bytes == NULL)
		return 1;

	edid1_raw* raw = (edid1_raw*)bytes;
	raw->num_sections = 3;
	make_displayid_extension(bytes + 128, false, true, true);
	make_displayid_extension(bytes + 256, true, false, false);
	make_displayid_extension(bytes + 384, false, true, true, true);

	edid1_info info;
	edid_decode(&info, raw);

	bool valid = info.displayid_block.num_detailed_timings == 2;
	if (valid) {
		const edid1_detailed_timing& progressive
			= info.displayid_block.detailed_timing[0];
		const edid1_detailed_timing& interlaced
			= info.displayid_block.detailed_timing[1];

		valid = progressive.pixel_clock == 14850
			&& progressive.h_active == 1920
			&& progressive.h_blank == 280
			&& progressive.h_sync_off == 88
			&& progressive.h_sync_width == 44
			&& progressive.v_active == 1080
			&& progressive.v_blank == 45
			&& progressive.v_sync_off == 4
			&& progressive.v_sync_width == 5
			&& progressive.interlaced == false
			&& progressive.misc == 3
			&& interlaced.interlaced == true
			&& interlaced.misc == 0;
	}

	free(bytes);
	if (!valid) {
		fprintf(stderr, "DisplayID Type I timing decode test failed\n");
		return 1;
	}

	printf("DisplayID Type I timing decode test passed\n");
	return 0;
}
