/*
 * Copyright 2003, Thomas Kurschel. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

/*!	DDC communication */


#include "ddc_int.h"
#include "ddc.h"
#include "i2c.h"

#include <KernelExport.h>
#include <OS.h>

#include <stdlib.h>
#include <string.h>


#define READ_RETRIES 4		// number of retries to read ddc data

#define TRACE_DDC
#ifdef TRACE_DDC
extern void _sPrintf(const char* format, ...);
#	define TRACE(x...) _sPrintf("DDC: " x)
#else
#	define TRACE(x...) ;
#endif


//! Verify checksum of DDC data.
static status_t
verify_checksum(const uint8 *data, size_t len)
{
	uint32 index;
	uint8 sum = 0;
	uint8 allOr = 0;

	for (index = 0; index < len; ++index, ++data) {
		sum += *data;
		allOr |= *data;
	}

	if (allOr == 0) {
		TRACE("%s: DDC information contains zeros only\n", __func__);
		return B_ERROR;
	}

	if (sum != 0) {
		TRACE("%s: Checksum error in DDC information\n", __func__);
		return B_IO_ERROR;
	}

	return B_OK;
}


static status_t
call_send_receive(const i2c_bus *bus, int slave_address,
	const uint8 *writeBuffer, size_t writeLength, uint8 *readBuffer,
	size_t readLength)
{
	i2c_send_receive send_receive = bus->send_receive;
	if (send_receive == NULL)
		send_receive = i2c_send_receive_callback;
	return send_receive(bus, slave_address, writeBuffer, writeLength, readBuffer,
		readLength);
}


//!	Read ddc2 data from monitor
static status_t
ddc2_read(const i2c_bus *bus, int start, uint8 *buffer, size_t length)
{
	status_t status = B_OK;
	uint8 writeBuffer[2];
	int i;

	writeBuffer[0] = start & 0xff;
	writeBuffer[1] = (start >> 8) & 0xff;

	for (i = 0; i < READ_RETRIES; ++i) {
		status = call_send_receive(bus, 0x50, writeBuffer,
			start < 0x100 ? 1 : 2, buffer, length);

		if (status != B_OK)
			TRACE("%s: DDC information read failure\n", __func__);

		if (status == B_OK) {
			status = verify_checksum(buffer, length);
			if (status == B_OK)
				break;

			dprintf("%s: DDC checksum incorrect!\n", __func__);
		}
	}

	return status;
}


/*!
	Reading VDIF has not been tested.
	it seems that almost noone supports VDIF which makes testing hard,
	but what's the point anyway?
*/
#if 0
static status_t
ddc2_read_vdif(const i2c_bus *bus, int start,
	void **vdif, size_t *vdif_len)
{
	status_t res;
	uint8 *data, *cur_data;
	int i;
	uint8 buffer[64];

	*vdif = NULL;
	*vdif_len = 0;

	res = ddc2_read(bus, start, buffer, 64);
	SHOW_INFO(2, "%x", buffer[0]);
	if (res != B_OK || buffer[0] == 0)
		return B_OK;

	// each block is 63 bytes plus 1 checksum long
	// we strip the checksum but store data directly into
	// buffer, so we need an extra byte for checksum of the last block
	data = malloc(buffer[0] * 63 + 1);
	if (data == NULL)
		return B_NO_MEMORY;

	cur_data = data;
	for (i = 0; i < buffer[0]; ++i) {
		ddc2_read(bus, start + i * 64, cur_data, 64);
		// strip checksum byte
		cur_data += 63;
	}

	*vdif_len = buffer[0] * 63;
	*vdif = data;
	return B_OK;
}
#endif


//	#pragma mark -


void
ddc2_init_timing(i2c_bus *bus)
{
	bus->send_receive = NULL;

	i2c_get100k_timing(&bus->timing);

	// VESA standard
	bus->timing.start_timeout = 550;
	bus->timing.byte_timeout = 2200;
	bus->timing.bit_timeout = 40;
	bus->timing.ack_start_timeout = 40;
	bus->timing.ack_timeout = 40;
}


static status_t
ddc2_set_edid_segment(const i2c_bus *bus, uint8 segment)
{
	return call_send_receive(bus, 0x30, &segment, sizeof(segment), NULL, 0);
}


/*
 * Read one 128-byte E-EDID extension block. Block 1 is directly addressed
 * with offset 0x80. Blocks 2+ use the DDC segment pointer (slave 0x30) and
 * offsets 0x00/0x80 at EDID slave 0x50.
 */
static status_t
ddc2_read_edid_extension(const i2c_bus *bus, uint32 block, uint8 *buffer)
{
	if (block == 0 || block > EDID1_MAX_EXTENSION_BLOCKS)
		return B_BAD_VALUE;

	uint8 offset = (block & 1) != 0 ? 0x80 : 0x00;
	if (block >= 2) {
		status_t status = ddc2_set_edid_segment(bus, block / 2);
		if (status != B_OK)
			return status;
	}

	return ddc2_read(bus, offset, buffer, 128);
}

//! Read base EDID and its bounded E-EDID extension chain via DDC2/E-EDID.
status_t
ddc2_read_edid1(const i2c_bus *bus, edid1_info *edid,
	void **vdif, size_t *vdifLength)
{
	edid1_raw raw[EDID1_MAX_EXTENSION_BLOCKS + 1];
	memset(raw, 0, sizeof(raw));

	// Best-effort reset: a prior interrupted transaction may have left an
	// E-EDID segment selected. Displays without a segment-pointer device NACK
	// this harmless probe; their base-block read still proceeds normally.
	(void)ddc2_set_edid_segment(bus, 0);

	status_t status = ddc2_read(bus, 0, (uint8 *)&raw[0], sizeof(edid1_raw));
	if (status != B_OK)
		return status;

	static const uint8 kEDIDHeader[8] = {
		0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00
	};
	if (memcmp(raw[0].header.pad, kEDIDHeader, sizeof(kEDIDHeader)) != 0) {
		TRACE("%s: invalid EDID base-block header\n", __func__);
		return B_BAD_DATA;
	}

	if (raw[0].version.version != 1 || raw[0].version.revision > 4) {
		TRACE("%s: EDID version or revision out of range\n", __func__);
		return B_ERROR;
	}

	uint32 extensionCount = raw[0].num_sections;
	if (extensionCount > EDID1_MAX_EXTENSION_BLOCKS) {
		TRACE("%s: EDID declares too many extension blocks (%" B_PRIu32 ")\n",
			__func__, extensionCount);
		return B_BUFFER_OVERFLOW;
	}

	// A previous interrupted read may have left the monitor's segment
	// pointer nonzero. If this EDID has block 2+, reset it before block 1.
	bool hasSegmentPointer = extensionCount >= 2;
	if (hasSegmentPointer) {
		status = ddc2_set_edid_segment(bus, 0);
		if (status != B_OK)
			return status;
	}

	for (uint32 block = 1; block <= extensionCount; block++) {
		status = ddc2_read_edid_extension(bus, block, (uint8 *)&raw[block]);
		if (status != B_OK) {
			if (hasSegmentPointer)
				(void)ddc2_set_edid_segment(bus, 0);
			TRACE("%s: failed to read extension block %" B_PRIu32 "\n",
				__func__, block);
			return status;
		}
	}

	// Leave the display's segment pointer at zero for subsequent reads.
	if (hasSegmentPointer) {
		status = ddc2_set_edid_segment(bus, 0);
		if (status != B_OK)
			return status;
	}

	edid_decode_extended(edid, raw, extensionCount);

	if (vdif != NULL)
		*vdif = NULL;
	if (vdifLength != NULL)
		*vdifLength = 0;

	return B_OK;
}
