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
	CHECK("QWord-aligned GGTT offset is valid",
		intel_haswell_bcs_fence_address_valid(0x1000));
	CHECK("zero GGTT offset is rejected",
		!intel_haswell_bcs_fence_address_valid(0));
	CHECK("non-QWord-aligned GGTT offset is rejected",
		!intel_haswell_bcs_fence_address_valid(0x1004));
	CHECK("Haswell address bit 5 must be clear",
		!intel_haswell_bcs_fence_address_valid(0x1020));
	CHECK("second DWORD slot remains QWord aligned",
		intel_haswell_bcs_fence_address_valid(0x1008));

	mi_flush_dw_dword_command lowFence(0x12345000, 0x55667788);
	mi_flush_dw_dword_command highFence(0x12345008, 0x11223344);

	CHECK("MI_FLUSH_DW uses immediate DWord post-sync and DWord length 1",
		lowFence.opcode == 0x13004001
			&& highFence.opcode == 0x13004001);
	CHECK("low sequence DWORD targets the first GGTT slot",
		lowFence.address == 0x12345000
			&& lowFence.destination_address_type == 1
			&& lowFence.data == 0x55667788);
	CHECK("high sequence DWORD targets the second GGTT slot",
		highFence.address == 0x12345008
			&& highFence.destination_address_type == 1
			&& highFence.data == 0x11223344);
	CHECK("each DWord MI_FLUSH_DW packet is four DWORDs",
		sizeof(lowFence) == 4 * sizeof(uint32)
			&& sizeof(highFence) == 4 * sizeof(uint32));
	CHECK("each fence packet preserves ring QWord alignment",
		(sizeof(lowFence) & 0x7) == 0
			&& (sizeof(highFence) & 0x7) == 0);

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell BCS fence test(s) failed\\n",
			sFailures);
		return 1;
	}

	printf("Haswell BCS fence packet tests passed\\n");
	return 0;
}
