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


	uint32 chvPte = 0;
	CHECK("Cherryview PTE encodes 39-bit physical address extension",
		intel_encode_chv_gtt_pte_non_snooped(0x0a12345000ULL, &chvPte)
			&& chvPte == 0xa12345001UL);
	CHECK("Cherryview PTE leaves GFDT and coherency fields clear",
		intel_encode_chv_gtt_pte_non_snooped(0x12345000ULL, &chvPte)
			&& (chvPte & 0x0f) == 1);
	CHECK("Cherryview PTE accepts highest 39-bit page",
		intel_encode_chv_gtt_pte_non_snooped(0x7fffffff000ULL, &chvPte)
			&& chvPte == 0xfffff7f1UL);
	CHECK("Cherryview PTE rejects unaligned address",
		!intel_encode_chv_gtt_pte_non_snooped(0x12345001ULL, &chvPte));
	CHECK("Cherryview PTE rejects address above 39 bits",
		!intel_encode_chv_gtt_pte_non_snooped(0x8000000000ULL, &chvPte));
	CHECK("Cherryview PTE rejects null output",
		!intel_encode_chv_gtt_pte_non_snooped(0x1000ULL, NULL));

	uint32 gen4Pte = 0;
	CHECK("Gen4 PTE uses non-snooped Main Memory mapping type 00",
		intel_encode_gen4_gtt_pte(0x12345000, &gen4Pte)
			&& gen4Pte == 0x12345001
			&& (gen4Pte & (3UL << 1)) == 0);
	CHECK("Gen4 PTE preserves 36-bit address extension",
		intel_encode_gen4_gtt_pte(0xa12345000ULL, &gen4Pte)
			&& gen4Pte == 0x123450a1);
	CHECK("Gen4 PTE rejects unaligned physical address",
		!intel_encode_gen4_gtt_pte(0x12345001, &gen4Pte));
	CHECK("Gen4 PTE rejects address above 36 bits",
		!intel_encode_gen4_gtt_pte(0x1000000000ULL, &gen4Pte));
	CHECK("Gen4 PTE rejects null output",
		!intel_encode_gen4_gtt_pte(0x1000, NULL));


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

	CHECK("32-bit flush page address accepted",
		intel_legacy_gtt_flush_page_address_is_valid(0xfffff000ULL, false));
	CHECK("32-bit flush page address above 4GB rejected",
		!intel_legacy_gtt_flush_page_address_is_valid(0x100000000ULL, false));
	CHECK("36-bit Iron Lake flush page address accepted",
		intel_legacy_gtt_flush_page_address_is_valid(0xfffff000ULL, true));
	CHECK("36-bit maximum page address accepted",
		intel_legacy_gtt_flush_page_address_is_valid(0xffffff000ULL, true));
	CHECK("Iron Lake flush page address above 36 bits rejected",
		!intel_legacy_gtt_flush_page_address_is_valid(0x1000000000ULL, true));
	CHECK("unaligned flush page address rejected",
		!intel_legacy_gtt_flush_page_address_is_valid(0x12345001ULL, true));

	if (sFailures != 0) {
		printf("%" B_PRId32 " legacy GTT PTE test(s) failed\n", sFailures);
		return 1;
	}

	printf("Intel legacy GTT PTE address tests passed\n");
	return 0;
}
