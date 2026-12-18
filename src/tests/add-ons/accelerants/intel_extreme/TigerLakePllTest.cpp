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
	fprintf(stderr, "FAIL: %s:%d: %s\\n", __FILE__, __LINE__, #expr); \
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

	struct dp_profile {
		uint32 rateKHz;
		int p;
		int q;
		int k;
		float dcoMHz;
	};
	static const dp_profile profiles[] = {
		{ 1620000, 5, 1, 2, 8100.0f },
		{ 2160000, 2, 2, 2, 8640.0f },
		{ 2700000, 3, 1, 2, 8100.0f },
		{ 3240000, 5, 1, 1, 9720.0f },
		{ 4320000, 2, 1, 2, 8640.0f },
		{ 5400000, 3, 1, 1, 8100.0f },
		{ 6480000, 3, 1, 1, 9720.0f },
		{ 8100000, 2, 1, 1, 8100.0f }
	};
	const uint32 references[] = {19200, 24000, 38400};

	CHECK(!ComputeDisplayPortDpll(2700000, 19200, NULL, &q, &k, &dco));
	CHECK(!ComputeDisplayPortDpll(2700000, 0, &p, &q, &k, &dco));
	CHECK(!ComputeDisplayPortDpll(148500, 24000, &p, &q, &k, &dco));

	for (uint32 r = 0; r < B_COUNT_OF(references); r++) {
		for (uint32 i = 0; i < B_COUNT_OF(profiles); i++) {
			p = q = k = 0;
			dco = 0;
			CHECK(ComputeDisplayPortDpll(profiles[i].rateKHz, references[r],
				&p, &q, &k, &dco));
			CHECK(p == profiles[i].p);
			CHECK(q == profiles[i].q);
			CHECK(k == profiles[i].k);
			CHECK(dco == profiles[i].dcoMHz);

			float recoveredRateKHz = dco * 1000.0f
				/ (5.0f * p * q * k) * 10.0f;
			CHECK(recoveredRateKHz > profiles[i].rateKHz - 1.0f);
			CHECK(recoveredRateKHz < profiles[i].rateKHz + 1.0f);
		}
	}

	printf("Tiger Lake PLL calculation tests passed\\n");
	return 0;
}
