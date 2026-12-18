/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "intel_legacy_gtt_pte.h"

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
	uint32 encoded = 0;

	CHECK("zero address encodes validly",
		intel_encode_legacy_gtt_address_36bit(0, &encoded)
			&& encoded == 0);

	CHECK("32-bit address is preserved",
		intel_encode_legacy_gtt_address_36bit(0x12345000, &encoded)
			&& encoded == 0x12345000);

	CHECK("36-bit high nibble maps to PTE bits 7:4",
		intel_encode_legacy_gtt_address_36bit(0xa12345000ULL, &encoded)
			&& encoded == 0x123450a0);

	CHECK("maximum 36-bit page address is accepted",
		intel_encode_legacy_gtt_address_36bit(0xffffff000ULL, &encoded)
			&& encoded == 0xfffff0f0);

	CHECK("unaligned address is rejected",
		!intel_encode_legacy_gtt_address_36bit(0x12345001, &encoded));

	CHECK("address above 36 bits is rejected",
		!intel_encode_legacy_gtt_address_36bit(0x1000000000ULL, &encoded));

	CHECK("null output is rejected",
		!intel_encode_legacy_gtt_address_36bit(0x1000, NULL));

	if (sFailures != 0) {
		printf("%" B_PRId32 " legacy GTT PTE test(s) failed\n", sFailures);
		return 1;
	}

	printf("Intel legacy GTT PTE address tests passed\n");
	return 0;
}
