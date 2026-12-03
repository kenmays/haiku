/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "commands.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\\n", name); \
			sFailures++; \
		} \
	} while (0)


int
main()
{
	mi_flush_dw_command packet(0x12345000, 0x1122334455667788ULL);

	CHECK("Haswell MI_FLUSH_DW opcode and QWord length",
		packet.opcode == 0x13004002);
	CHECK("destination uses GGTT address type",
		packet.address == (0x12345000 | (1 << 2))
			&& (packet.address & 0x3) == 0);
	CHECK("QWord low immediate data",
		packet.data_low == 0x55667788);
	CHECK("QWord high immediate data",
		packet.data_high == 0x11223344);
	CHECK("packet is four DWords",
		sizeof(packet) == 4 * sizeof(uint32));
	CHECK("packet size is 8-byte aligned",
		(sizeof(packet) & 0x7) == 0);

	mi_flush_dw_command alignedPacket(0x12345007, 0x89abcdef);
	CHECK("destination address is rounded down to QWord boundary",
		packet.address == (0x12345000 | (1 << 2))
			&& alignedPacket.address == (0x12345000 | (1 << 2)));
	CHECK("32-bit sequence is carried in low QWord DWord",
		alignedPacket.data_low == 0x89abcdef
			&& alignedPacket.data_high == 0);

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell BCS fence test(s) failed\\n",
			sFailures);
		return 1;
	}

	printf("Haswell BCS fence packet tests passed\\n");
	return 0;
}
