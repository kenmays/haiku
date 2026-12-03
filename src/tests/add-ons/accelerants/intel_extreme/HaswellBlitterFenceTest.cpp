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
	CHECK("second DWord slot remains QWord aligned",
		intel_haswell_bcs_fence_address_valid(0x1008));

	uint64 sampledValue = 0;
	CHECK("stable high/low/high sample is accepted",
		intel_haswell_bcs_sync_value_sample(3, 0x12345678, 3,
			&sampledValue)
			&& sampledValue == 0x0000000312345678ULL);
	CHECK("sample crossing high-DWORD update is retried",
		!intel_haswell_bcs_sync_value_sample(3, 0, 4, &sampledValue));
	CHECK("old high plus wrapped low remains below the new epoch",
		intel_haswell_bcs_sync_value_sample(3, 0, 3, &sampledValue)
			&& sampledValue < 0x0000000400000000ULL);

	mi_flush_dw_dword_command lowFence(0x12345000, 0x55667788);
	mi_flush_dw_dword_command highFence(0x12345008, 0x11223344);

	CHECK("MI_FLUSH_DW uses immediate DWord post-sync and length 1",
		lowFence.opcode == 0x13004001
			&& highFence.opcode == 0x13004001);
	CHECK("low DWord targets the first GGTT slot",
		lowFence.address == (0x12345000 | (1 << 2))
			&& lowFence.data == 0x55667788);
	CHECK("high DWord targets the second GGTT slot",
		highFence.address == (0x12345008 | (1 << 2))
			&& highFence.data == 0x11223344);
	CHECK("MI_FLUSH_DW DWord packet contains three DWords",
		sizeof(lowFence) == 3 * sizeof(uint32)
			&& sizeof(highFence) == 3 * sizeof(uint32));
	CHECK("QueueCommands padding preserves ring QWord alignment",
		((sizeof(lowFence) + sizeof(uint32)) & 0x7) == 0
			&& ((sizeof(highFence) + sizeof(uint32)) & 0x7) == 0);

	if (sFailures != 0) {
		printf("%" B_PRId32 " Haswell BCS fence test(s) failed\n",
			sFailures);
		return 1;
	}

	printf("Haswell BCS fence packet tests passed\n");
	return 0;
}
