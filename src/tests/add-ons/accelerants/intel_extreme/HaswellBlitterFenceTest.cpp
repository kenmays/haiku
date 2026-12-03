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
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


int
main()
{
	CHECK("QWord-aligned GGTT offset is valid",
		intel_haswell_bcs_fence_address_valid(0x1000));
	CHECK("zero GGTT offset is rejected",
		!intel_haswell_bcs_fence_address_valid(0));
	CHECK("non-QWord-aligned GGTT offset is rejected",
		!intel_haswell_bcs_fence_address_valid(0x1004));
	CHECK("Haswell address bit 5 must be clear",
		!intel_haswell_bcs_fence_address_valid(0x1020));
	CHECK("next valid QWord/cache-line offset is accepted",
		intel_haswell_bcs_fence_address_valid(0x1040));

	mi_flush_dw_command packet(0x12345000, 0x1122334455667788ULL);

	CHECK("Haswell MI_FLUSH_DW opcode and QWord length",
		packet.opcode == 0x13004002);
	CHECK("destination address is QWord aligned",
		packet.address == 0x12345000
			&& (packet.address & 0x7) == 0);
	CHECK("destination address type selects GGTT",
		packet.destination_address_type == 1);
	CHECK("QWord low immediate data",
		packet.data_low == 0x55667788);
	CHECK("QWord high immediate data",
		packet.data_high == 0x11223344);
	CHECK("packet is five DWords",
		sizeof(packet) == 5 * sizeof(uint32));
	CHECK("five-DWORD packet needs one trailing DWORD for ring alignment",
		(sizeof(packet) & 0x7) == 4);
	CHECK("valid aligned scratch address accepted",
		intel_haswell_bcs_fence_address_valid(0x12345000));
	CHECK("zero scratch offset rejected",
		!intel_haswell_bcs_fence_address_valid(0));
	CHECK("non-QWord-aligned scratch address rejected",
		!intel_haswell_bcs_fence_address_valid(0x12345004));
	CHECK("Haswell address bit 5 rejected",
		!intel_haswell_bcs_fence_address_valid(0x12345020));

	mi_flush_dw_command alignedPacket(0x12345007, 0x89abcdef);
	CHECK("destination address is rounded down to QWord boundary",
		alignedPacket.address == 0x12345000);
	CHECK("QWord sequence is preserved in both immediate DWORDs",
		alignedPacket.data_low == 0x89abcdef
			&& alignedPacket.data_high == 0);

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell BCS fence test(s) failed\n",
			sFailures);
		return 1;
	}

	printf("Haswell BCS fence packet tests passed\n");
	return 0;
}
