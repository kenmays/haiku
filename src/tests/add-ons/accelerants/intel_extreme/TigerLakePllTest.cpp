/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "TigerLakePLL.h"
#include "accelerant.h"
#include "accelerant_protos.h"

#include <stdio.h>

accelerant_info* gInfo = NULL;

// ProgramPLL is linked from TigerLakePLL.cpp, but these math-only tests do
// not access MMIO.
void
spin(bigtime_t)
{
}

int
_sPrintf(const char*, ...)
{
	return 0;
}

status_t
intel_tgl_request_display_voltage_before_frequency_change(void)
{
	return B_OK;
}


status_t
intel_tgl_request_display_voltage_after_frequency_change(uint32)
{
	return B_OK;
}

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #expr); \
	return 1; \
} } while (0)

int
main()
{
	const int clocks[] = {25175, 65000, 74250, 148500, 297000, 594000};
	for (uint32 i = 0; i < B_COUNT_OF(clocks); i++) {
		int p = 0;
		int q = 0;
		int k = 0;
		float dco = 0;
		CHECK(ComputeHdmiDpll(clocks[i], &p, &q, &k, &dco));
		CHECK(p == 2 || p == 3 || p == 5 || p == 7);
		CHECK(q >= 1 && q <= 255);
		CHECK(k >= 1 && k <= 3);
		float recovered = dco * 1000.0f / (5.0f * p * q * k);
		CHECK(recovered > clocks[i] - 1.0f);
		CHECK(recovered < clocks[i] + 1.0f);
	}

	int p = 0;
	int q = 0;
	int k = 0;
	float dco = 0;
	CHECK(!ComputeHdmiDpll(0, &p, &q, &k, &dco));
	CHECK(!ComputeHdmiDpll(148500, NULL, &q, &k, &dco));
	CHECK(!ComputeDisplayPortDpll(0, &p, &q, &k, &dco));
	CHECK(!ComputeDisplayPortDpll(148500, &p, NULL, &k, &dco));
	CHECK(ComputeDisplayPortDpll(148500, &p, &q, &k, &dco));
	CHECK(p == 3 && q == 1 && k == 2 && dco == 8100.0f);
	CHECK(dco / (5.0f * p * q * k) == 270.0f);

	printf("Tiger Lake PLL calculation tests passed\n");
	return 0;
}
