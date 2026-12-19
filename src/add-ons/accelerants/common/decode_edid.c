/*
 * Copyright 2003, Thomas Kurschel. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */


/*!
	Part of DDC driver

	EDID decoder.

	The EDID information is tightly packed; this file takes care of
	converting it to a usable structure.
*/


#include "edid.h"

#include <KernelExport.h>

#include <ctype.h>
#include <string.h>


//
// from hereon a bunch of decoders follow for each EDID section
//

static void
decode_vendor(edid1_vendor *vendor, const edid1_vendor_raw *raw)
{
	vendor->manufacturer[0] = raw->c1 + '@';
	vendor->manufacturer[1] = ((raw->c2_high << 3) | raw->c2_low) + '@';
	vendor->manufacturer[2] = raw->c3 + '@';
	vendor->manufacturer[3] = 0;
	vendor->prod_id = B_LENDIAN_TO_HOST_INT16(raw->prod_id);
	vendor->serial = B_LENDIAN_TO_HOST_INT32(raw->serial);
	vendor->week = raw->week;
	vendor->year = raw->year + 1990;
}


static void
decode_version(edid1_version *version, const edid1_version_raw *raw)
{
	version->version = raw->version;
	version->revision = raw->revision;
}


static void
decode_display(edid1_display *display, const edid1_display_raw *raw)
{
	// We need to dig into one of the union to get the first
	// bit which should always align. then we can pick the right
	// data structure to parse.
	display->input_type = raw->analog_params.input_type;

	if (display->input_type != 0) {
		// digital
		display->digital_params.bit_depth = 0;
		if (raw->digital_params.bit_depth > 0 && raw->digital_params.bit_depth < 7)
			display->digital_params.bit_depth = raw->digital_params.bit_depth * 2 + 4;
		display->digital_params.interface = raw->digital_params.interface;
	} else {
		// analog
		display->analog_params.input_voltage = raw->analog_params.input_voltage;
		display->analog_params.setup = raw->analog_params.setup;
		display->analog_params.sep_sync = raw->analog_params.sep_sync;
		display->analog_params.comp_sync = raw->analog_params.comp_sync;
		display->analog_params.sync_on_green = raw->analog_params.sync_on_green;
		display->analog_params.sync_serr = raw->analog_params.sync_serr;
	}

	display->h_size = raw->h_size;
	display->v_size = raw->v_size;
	display->gamma = raw->gamma;

	display->dpms_standby = raw->dpms_standby;
	display->dpms_suspend = raw->dpms_suspend;
	display->dpms_off = raw->dpms_off;
	display->display_type = raw->display_type;
	display->std_colour_space = raw->std_colour_space;
	display->preferred_timing_mode = raw->preferred_timing_mode;
	display->gtf_supported = raw->gtf_supported;

	display->red_x = ((uint16)raw->red_x << 2) | raw->red_x_low;
	display->red_y = ((uint16)raw->red_y << 2) | raw->red_y_low;
	display->green_x = ((uint16)raw->green_x << 2) | raw->green_x_low;
	display->green_y = ((uint16)raw->green_y << 2) | raw->green_y_low;
	display->blue_x = ((uint16)raw->blue_x << 2) | raw->blue_x_low;
	display->blue_y = ((uint16)raw->blue_y << 2) | raw->blue_y_low;
	display->white_x = ((uint16)raw->white_x << 2) | raw->white_x_low;
	display->white_y = ((uint16)raw->white_y << 2) | raw->white_y_low;
}


static void
decode_std_timing(edid1_std_timing *timing, const edid1_std_timing_raw *raw)
{
	timing->h_size = (raw->timing.h_size + 31) * 8;
	timing->ratio = raw->timing.ratio;

	switch (raw->timing.ratio) {
		case 0:
			timing->v_size = timing->h_size;
			break;

		case 1:
			timing->v_size = timing->h_size * 3 / 4;
			break;

		case 2:
			timing->v_size = timing->h_size * 4 / 5;
			break;

		case 3:
			timing->v_size = timing->h_size * 9 / 16;
			break;
	}
	timing->refresh = raw->timing.refresh + 60;
	timing->id = raw->id;
}


static void
decode_whitepoint(edid1_whitepoint *whitepoint, const edid1_whitepoint_raw *raw)
{
	whitepoint[0].index = raw->index1;
	whitepoint[0].white_x = ((uint16)raw->white_x1 << 2) | raw->white_x1_low;
	whitepoint[0].white_y = ((uint16)raw->white_y1 << 2) | raw->white_y1_low;
	whitepoint[0].gamma = raw->gamma1;

	whitepoint[1].index = raw->index2;
	whitepoint[1].white_x = ((uint16)raw->white_x2 << 2) | raw->white_x2_low;
	whitepoint[1].white_y = ((uint16)raw->white_y2 << 2) | raw->white_y2_low;
	whitepoint[1].gamma = raw->gamma2;
}


static void
decode_detailed_timing(edid1_detailed_timing *timing,
	const edid1_detailed_timing_raw *raw)
{
	timing->pixel_clock = raw->pixel_clock;
	timing->h_active = ((uint16)raw->h_active_high << 8) | raw->h_active;
	timing->h_blank = ((uint16)raw->h_blank_high << 8) | raw->h_blank;
	timing->v_active = ((uint16)raw->v_active_high << 8) | raw->v_active;
	timing->v_blank = ((uint16)raw->v_blank_high << 8) | raw->v_blank;
	timing->h_sync_off = ((uint16)raw->h_sync_off_high << 8) | raw->h_sync_off;
	timing->h_sync_width = ((uint16)raw->h_sync_width_high << 8) | raw->h_sync_width;
	timing->v_sync_off = ((uint16)raw->v_sync_off_high << 4) | raw->v_sync_off;
	timing->v_sync_width = ((uint16)raw->v_sync_width_high << 4) | raw->v_sync_width;
	timing->h_size = ((uint16)raw->h_size_high << 8) | raw->h_size;
	timing->v_size = ((uint16)raw->v_size_high << 8) | raw->v_size;
	timing->h_border = raw->h_border;
	timing->v_border = raw->v_border;
	timing->interlaced = raw->interlaced;
	timing->stereo = raw->stereo;
	timing->sync = raw->sync;
	timing->misc = raw->misc;
}


//! copy string until 0xa, removing trailing spaces
static void
copy_str(char *dest, const uint8 *src, size_t len)
{
	uint32 i;

	// copy until 0xa
	for (i = 0; i < len; i++) {
		if (*src == 0xa)
			break;
		if (!isgraph(*src) && *src != 0x20)
			break;
		*dest++ = *src++;
	}

	// remove trailing spaces
	while (i-- > 0) {
		if (*(dest - 1) != ' ')
			break;

		dest--;
	}

	*dest = '\0';
}


static void
decode_detailed_monitor(edid1_detailed_monitor *monitor,
	const edid1_detailed_monitor_raw *raw, bool enableExtra)
{
	int i, j;

	for (i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; ++i, ++monitor, ++raw) {

		// workaround: normally, all four bytes must be zero for detailed
		// description, but at least some Formac monitors violate that:
		// they have some additional info that start at zero_4(!),
		// so even if only the first two _or_ the other two bytes are
		// zero, we accept it as a monitor description block
		if (enableExtra
			&& ((raw->extra.zero_0[0] == 0 && raw->extra.zero_0[1] == 0)
				|| (raw->extra.zero_0[2] == 0 && raw->extra.zero_4 == 0))) {
			monitor->monitor_desc_type = raw->extra.monitor_desc_type;

			switch (raw->extra.monitor_desc_type) {
				case EDID1_SERIAL_NUMBER:
					copy_str(monitor->data.serial_number, 
						raw->extra.data.serial_number, EDID1_EXTRA_STRING_LEN);
					break;

				case EDID1_ASCII_DATA:
					copy_str(monitor->data.ascii_data, 
						raw->extra.data.ascii_data, EDID1_EXTRA_STRING_LEN);
					break;

				case EDID1_MONITOR_RANGES:
					monitor->data.monitor_range = raw->extra.data.monitor_range;
					break;

				case EDID1_MONITOR_NAME:
					copy_str(monitor->data.monitor_name, 
						raw->extra.data.monitor_name, EDID1_EXTRA_STRING_LEN);
					break;

				case EDID1_ADD_COLOUR_POINTER:
					decode_whitepoint(monitor->data.whitepoint, 
						&raw->extra.data.whitepoint);
					break;

				case EDID1_ADD_STD_TIMING:
					for (j = 0; j < EDID1_NUM_EXTRA_STD_TIMING; ++j) {
						decode_std_timing(&monitor->data.std_timing[j],
							&raw->extra.data.std_timing[j]);
					}
					break;
			}
		} else if (raw->detailed_timing.pixel_clock > 0) {
			monitor->monitor_desc_type = EDID1_IS_DETAILED_TIMING;
			decode_detailed_timing(&monitor->data.detailed_timing,
				&raw->detailed_timing);
		}
	}
}


typedef struct cta_vic_timing {
	uint8 vic;
	uint16 pixel_clock;
	uint16 h_active;
	uint16 h_total;
	uint16 h_sync_start;
	uint16 h_sync_end;
	uint16 v_active;
	uint16 v_total;
	uint16 v_sync_start;
	uint16 v_sync_end;
	bool interlaced;
	bool positive_sync;
} cta_vic_timing;


// CTA-861 VICs with fixed standardized timings. Pixel clocks use 10 kHz units.
static const cta_vic_timing kCtaVicTimings[] = {
	{1, 2517, 640, 800, 656, 752, 480, 525, 490, 492, false, false},
	{2, 2700, 720, 858, 736, 798, 480, 525, 489, 495, false, false},
	{4, 7425, 1280, 1650, 1390, 1430, 720, 750, 725, 730, false, true},
	{5, 7425, 1920, 2200, 2008, 2052, 1080, 1125, 1084, 1089, true, true},
	{16, 14850, 1920, 2200, 2008, 2052, 1080, 1125, 1084, 1089, false, true},
	{17, 2700, 720, 864, 732, 796, 576, 625, 581, 586, false, false},
	{19, 7425, 1280, 1980, 1720, 1760, 720, 750, 725, 730, false, true},
	{20, 7425, 1920, 2640, 2448, 2492, 1080, 1125, 1084, 1089, true, true},
	{31, 14850, 1920, 2640, 2448, 2492, 1080, 1125, 1084, 1089, false, true},
	{32, 7425, 1920, 2750, 2558, 2602, 1080, 1125, 1084, 1089, false, true},
	{33, 7425, 1920, 2640, 2448, 2492, 1080, 1125, 1084, 1089, false, true},
	{34, 7425, 1920, 2200, 2008, 2052, 1080, 1125, 1084, 1089, false, true},
	{93, 29700, 3840, 5500, 5116, 5204, 2160, 2250, 2168, 2178, false, true},
	{94, 29700, 3840, 5280, 4896, 4984, 2160, 2250, 2168, 2178, false, true},
	{95, 29700, 3840, 4400, 4016, 4104, 2160, 2250, 2168, 2178, false, true},
	{96, 59400, 3840, 5280, 4896, 4984, 2160, 2250, 2168, 2178, false, true},
	{97, 59400, 3840, 4400, 4016, 4104, 2160, 2250, 2168, 2178, false, true}
};


static bool
decode_cta_vic(edid1_detailed_timing* timing, uint8 vic)
{
	for (uint32 i = 0; i < sizeof(kCtaVicTimings) / sizeof(kCtaVicTimings[0]);
			i++) {
		const cta_vic_timing* v = &kCtaVicTimings[i];
		if (v->vic != vic)
			continue;
		memset(timing, 0, sizeof(*timing));
		timing->pixel_clock = v->pixel_clock;
		timing->h_active = v->h_active;
		timing->h_blank = v->h_total - v->h_active;
		timing->h_sync_off = v->h_sync_start - v->h_active;
		timing->h_sync_width = v->h_sync_end - v->h_sync_start;
		timing->v_active = v->v_active;
		timing->v_blank = v->v_total - v->v_active;
		timing->v_sync_off = v->v_sync_start - v->v_active;
		timing->v_sync_width = v->v_sync_end - v->v_sync_start;
		timing->sync = 3;
		timing->misc = v->positive_sync ? 3 : 0;
		timing->interlaced = v->interlaced;
		return true;
	}
	return false;
}


static void
decode_cta_block(edid1_info *edid, const cta_raw *raw)
{
	unsigned int i;
	unsigned int dataEnd = raw->offset == 0 ? 127 : raw->offset;
	cta_info* cta = &edid->cta_block;
	cta->tag = raw->tag;
	cta->revision = raw->revision;
	cta->num_native_detailed = raw->num_native_detailed;
	cta->ycbcr422_supported = raw->ycbcr422;
	cta->ycbcr444_supported = raw->ycbcr444;
	cta->audio_supported = raw->audio;
	cta->underscan = raw->underscan;
	cta->num_data_blocks = 0;
	cta->num_detailed_timings = 0;

	if (raw->offset != 0 && (raw->offset < 4 || raw->offset > 127))
		return;

	// Parse bounded data blocks and translate supported Video Data Block
	// Short Video Descriptors into their fixed CTA-861 timings.
	for (i = 4; i < dataEnd;) {
		const cta_data_block* block
			= (const cta_data_block*)&((const uint8*)raw)[i];
		unsigned int blockSize = (unsigned int)block->length + 1;
		if (blockSize > dataEnd - i)
			break;

		if (cta->num_data_blocks < sizeof(cta->data_blocks)
				/ sizeof(cta->data_blocks[0])) {
			memcpy(&cta->data_blocks[cta->num_data_blocks++], block,
				blockSize);
		}

		if (block->tag_code == 2) {
			for (unsigned int j = 0; j < block->length; j++) {
				uint8 vic = block->video.vic0;
				if (j != 0)
					vic = block->video.vic[j - 1];
				vic &= 0x7f; // SVD native flag is not part of the VIC
				if (vic == 0 || cta->num_detailed_timings
						>= sizeof(cta->detailed_timing)
							/ sizeof(cta->detailed_timing[0]))
					continue;
				if (decode_cta_vic(&cta->detailed_timing[
						cta->num_detailed_timings], vic)) {
					cta->num_detailed_timings++;
				}
			}
		}
		i += blockSize;
	}

	if (raw->offset == 0)
		return;

	// Append CTA detailed timing descriptors after SVD-derived modes.
	for (i = raw->offset; i + sizeof(edid1_detailed_timing_raw) <= 127;
			i += sizeof(edid1_detailed_timing_raw)) {
		const edid1_detailed_timing_raw* timing =
			(const edid1_detailed_timing_raw*)&((const uint8*)raw)[i];
		if (timing->pixel_clock == 0 || cta->num_detailed_timings
				>= sizeof(cta->detailed_timing)
					/ sizeof(cta->detailed_timing[0]))
			continue;
		decode_detailed_timing(
			&cta->detailed_timing[cta->num_detailed_timings++], timing);
	}
}

static uint16
displayid_read_le16(const uint8* data)
{
	return (uint16)data[0] | ((uint16)data[1] << 8);
}


static void
decode_displayid_block(edid1_info *edid, const displayid_raw *raw)
{
	displayid_info* displayID = &edid->displayid_block;
	const uint8* data = raw->data;
	unsigned int offset = 0;
	unsigned int dataLength = raw->length;

	displayID->tag = raw->tag;
	displayID->version = raw->version;
	displayID->extension_count = raw->extension_count;
	displayID->num_detailed_timings = 0;

	// DisplayID 1.x has a five-byte extension header followed by the
	// declared payload and checksum. Never walk beyond that payload.
	if (raw->version < 0x12 || raw->version > 0x13 || dataLength > 121)
		return;

	while (offset + 3 <= dataLength) {
		uint8 tag = data[offset];
		uint8 revision = data[offset + 1];
		unsigned int blockLength = data[offset + 2];
		const uint8* payload = &data[offset + 3];
		unsigned int i;

		offset += 3;
		if (blockLength > dataLength - offset)
			break;

		// DisplayID 1.3 Type I detailed timings use 20-byte records.
		// Other timing block types/revisions are deliberately not guessed.
		if (tag == 0x03 && (revision & 0x07) == 0x01
			&& blockLength != 0 && blockLength % 20 == 0) {
			unsigned int count = blockLength / 20;
			for (i = 0; i < count
					&& displayID->num_detailed_timings
						< sizeof(displayID->detailed_timing)
							/ sizeof(displayID->detailed_timing[0]); i++) {
				const uint8* timingData = &payload[i * 20];
				edid1_detailed_timing timing;
				uint32 pixelClock = (uint32)timingData[0]
					| ((uint32)timingData[1] << 8)
					| ((uint32)timingData[2] << 16);
				uint8 options = timingData[3];
				uint16 hFrontPorch = displayid_read_le16(&timingData[8])
					& 0x7fff;
				uint16 vFrontPorch = displayid_read_le16(&timingData[16])
					& 0x7fff;
				uint16 hActive = displayid_read_le16(&timingData[4]);
				uint16 hBlank = displayid_read_le16(&timingData[6]);
				uint16 hSyncWidth = displayid_read_le16(&timingData[10]);
				uint16 vActive = displayid_read_le16(&timingData[12]);
				uint16 vBlank = displayid_read_le16(&timingData[14]);
				uint16 vSyncWidth = displayid_read_le16(&timingData[18]);

				// DisplayID values are encoded as value minus one. The
				// Haiku timing structure uses 16-bit fields, so reject values
				// that cannot be represented after decoding.
				if (pixelClock >= 0xffff || hActive == 0xffff
					|| hBlank == 0xffff || hSyncWidth == 0xffff
					|| vActive == 0xffff || vBlank == 0xffff
					|| vSyncWidth == 0xffff
					|| hFrontPorch == 0x7fff
					|| vFrontPorch == 0x7fff
					|| (uint32)hFrontPorch + hSyncWidth + 2 > (uint32)hBlank + 1
					|| (uint32)vFrontPorch + vSyncWidth + 2 > (uint32)vBlank + 1)
					continue;

				timing.pixel_clock = (uint16)(pixelClock + 1);
				timing.h_active = hActive + 1;
				timing.h_blank = hBlank + 1;
				timing.h_sync_off = hFrontPorch + 1;
				timing.h_sync_width = hSyncWidth + 1;
				timing.v_active = vActive + 1;
				timing.v_blank = vBlank + 1;
				timing.v_sync_off = vFrontPorch + 1;
				timing.v_sync_width = vSyncWidth + 1;
				timing.h_size = 0;
				timing.v_size = 0;
				timing.h_border = 0;
				timing.v_border = 0;
				timing.interlaced = (options & 0x10) != 0;
				timing.stereo = 0;
				timing.sync = 3;
				timing.misc = ((timingData[9] & 0x80) != 0 ? 1 : 0)
					| ((timingData[17] & 0x80) != 0 ? 2 : 0);

				if (pixelClock == 0 || timing.h_active == 0
					|| timing.v_active == 0 || timing.h_blank == 0
					|| timing.v_blank == 0)
					continue;

				displayID->detailed_timing[
					displayID->num_detailed_timings++] = timing;
			}
		}

		offset += blockLength;
	}
}


//	#pragma mark -


//!	Main function to decode edid data
void
edid_decode(edid1_info *edid, const edid1_raw *raw)
{
	int i;
	bool ctaDecoded = false;
	bool displayIDDecoded = false;
	memset(edid, 0, sizeof(edid1_info));

	decode_vendor(&edid->vendor, &raw->vendor);
	decode_version(&edid->version, &raw->version);
	decode_display(&edid->display, &raw->display);	

	edid->established_timing = raw->established_timing;

	for (i = 0; i < EDID1_NUM_STD_TIMING; ++i) {
		decode_std_timing(&edid->std_timing[i], &raw->std_timing[i]);
	}

	decode_detailed_monitor(edid->detailed_monitor, raw->detailed_monitor,
		edid->version.version == 1 && edid->version.revision >= 1);

	edid->num_sections = raw->num_sections;

	for (i = 1; i < 1 + edid->num_sections; i++) {
		const uint8* extension = (const uint8*)&raw[i];
		switch (extension[0]) {
			case 0x02: {
				const cta_raw* cta = (const cta_raw*)extension;
				if (!ctaDecoded && (cta->offset == 0
						|| (cta->offset >= 4 && cta->offset <= 127))) {
					decode_cta_block(edid, cta);
					ctaDecoded = true;
				}
				break;
			}
			case 0x70:
				if (!displayIDDecoded) {
					decode_displayid_block(edid, (const displayid_raw*)extension);
					displayIDDecoded = true;
				}
				break;
			default:
				break;
		}
	}
}
