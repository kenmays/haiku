/*
 * Copyright 2006-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 *		Adrien Destugues, pulkomandy@pulkomandy.tk
 */

#include "accelerant_protos.h"
#include "accelerant.h"
#include "intel_extreme.h"
#include "pll.h"

#include <stdio.h>
#include <stdlib.h>

struct accelerant_info* gInfo;

const struct  test_device {
	uint32 type;
	const char* name;
} kTestDevices[] = {
	{INTEL_MODEL_915, "915"},
	{INTEL_MODEL_945, "945"},
	{INTEL_MODEL_965, "965"},
	{INTEL_MODEL_G33, "G33"},
	{INTEL_MODEL_G45, "G45"},
	{INTEL_MODEL_PINE, "PineView"},
	{INTEL_MODEL_ILKG, "IronLake"},
	{INTEL_MODEL_SNBG, "SandyBridge"},
	{INTEL_MODEL_IVBG, "IvyBridge"}
};


// This is a function from app_server which the accelerant calls, we need an
// implementation so pll.cpp can link.
extern "C" void spin(long long int) {
}


static void
simulate_mode(display_mode* mode, int j)
{
	mode->timing.flags = 0;
	if (j == 0)
		mode->timing.pixel_clock = uint32(75.2 * 1000);
	else
		mode->timing.pixel_clock = uint32(146.25 * 1000);
	mode->timing.h_display = 1366;
	mode->timing.h_sync_start = 1414;
	mode->timing.h_sync_end = 1478;
	mode->timing.h_total = 1582;

	mode->timing.v_display = 768;
	mode->timing.v_sync_start = 772;
	mode->timing.v_sync_end = 779;
	mode->timing.v_total = 792;

	mode->virtual_width = 1366;
	mode->virtual_height = 768;
}


static int sVlvFailures = 0;

static void
check_vlv_clock(uint32 target, uint32 n, uint32 p1, uint32 p2,
	uint32 m1, uint32 m2, uint32 expectedDot)
{
	pll_divisors output;
	status_t status = compute_vlv_pll_divisors(target, &output);
	if (status != B_OK) {
		fprintf(stderr, "FAIL: VLV %u kHz returned %d\n",
			target, status);
		sVlvFailures++;
		return;
	}

	uint32 vco = (100000 * output.m + output.n / 2) / output.n;
	uint32 dot = (vco + output.p / 2) / output.p;
	if (output.n != n || output.p1 != p1 || output.p2 != p2
		|| output.m1 != m1 || output.m2 != m2 || dot != expectedDot) {
		fprintf(stderr, "FAIL: VLV %u kHz divider mismatch: "
			"N=%u P1=%u P2=%u M1=%u M2=%u dot=%u\n",
			target, output.n, output.p1, output.p2, output.m1,
			output.m2, dot);
		sVlvFailures++;
	}
}


static void
test_vlv_pll_calculator()
{
	// Golden results from upstream i915's ValleyView search and clock math.
	check_vlv_clock(27000, 1, 2, 20, 2, 27, 27000);
	check_vlv_clock(65000, 2, 3, 6, 3, 39, 65000);
	check_vlv_clock(74250, 5, 2, 8, 3, 99, 74250);
	check_vlv_clock(148500, 5, 2, 4, 3, 99, 148500);
	check_vlv_clock(162000, 5, 3, 2, 3, 81, 162000);
	check_vlv_clock(25175, 3, 3, 12, 2, 68, 25185);

	pll_divisors output;
	if (compute_vlv_pll_divisors(0, &output) != B_BAD_VALUE
		|| output.n != 0 || output.p != 0) {
		fprintf(stderr, "FAIL: VLV zero clock was not rejected safely\n");
		sVlvFailures++;
	}
	if (compute_vlv_pll_divisors(24999, &output) != B_BAD_VALUE) {
		fprintf(stderr, "FAIL: VLV clock below minimum was accepted\n");
		sVlvFailures++;
	}
	if (compute_vlv_pll_divisors(270001, &output) != B_BAD_VALUE) {
		fprintf(stderr, "FAIL: VLV clock above maximum was accepted\n");
		sVlvFailures++;
	}
	if (compute_vlv_pll_divisors(27000, NULL) != B_BAD_VALUE) {
		fprintf(stderr, "FAIL: VLV null output was not rejected\n");
		sVlvFailures++;
	}
}


int
main(void)
{
	// First we simulate our global card info structs
	gInfo = (accelerant_info*)malloc(sizeof(accelerant_info));
	if (gInfo == NULL) {
		fprintf(stderr, "Unable to malloc artificial gInfo!\n");
		return 1;
	}

	gInfo->shared_info = (intel_shared_info*)malloc(sizeof(intel_shared_info));
	if (gInfo->shared_info == NULL) {
		fprintf(stderr, "Unable to malloc shared_info!\n");
		free(gInfo);
		return 2;
	}

	for (uint32 index = 0; index < (sizeof(kTestDevices) / sizeof(test_device));
		index++) {
		gInfo->shared_info->device_type = kTestDevices[index].type;
		fprintf(stderr, "=== %s (Generation %d)\n",  kTestDevices[index].name,
			gInfo->shared_info->device_type.Generation());

		if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_SER5)) {
			printf("Is series 5\n");
			gInfo->shared_info->pll_info.reference_frequency = 120000;
			gInfo->shared_info->pll_info.max_frequency = 350000;
			gInfo->shared_info->pll_info.min_frequency = 20000;
			gInfo->shared_info->pch_info = INTEL_PCH_CPT;
		} else if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_9xx)) {
			printf("Is 9xx\n");
			gInfo->shared_info->pll_info.reference_frequency = 96000;
			gInfo->shared_info->pll_info.max_frequency = 400000;
			gInfo->shared_info->pll_info.min_frequency = 20000;
		} else {
			printf("Is other\n");
			gInfo->shared_info->pll_info.reference_frequency = 96000;
			gInfo->shared_info->pll_info.max_frequency = 400000;
			gInfo->shared_info->pll_info.min_frequency = 20000;
		}

		pll_divisors output;
		for (uint32 j = 0; j < 2; j++) {
			display_mode fakeMode;
			simulate_mode(&fakeMode, j);
			compute_pll_divisors(&fakeMode, &output, false);

			printf("%d -> %d\n", fakeMode.timing.pixel_clock,
				gInfo->shared_info->pll_info.reference_frequency * output.m
					/ (output.n * output.p));
		}
	}

	test_vlv_pll_calculator();

	// The standalone calculator must not accidentally enable the legacy
	// modesetting dispatcher for ValleyView.
	gInfo->shared_info->device_type = INTEL_MODEL_VLVM;
	display_mode blockedMode;
	simulate_mode(&blockedMode, 0);
	pll_divisors blockedOutput = {1, 1, 1, 1, 1, 1, 1};
	status_t blockedStatus = compute_pll_divisors(&blockedMode.timing,
		&blockedOutput, false);
	if (blockedStatus != B_NOT_SUPPORTED || blockedOutput.p != 0
		|| blockedOutput.n != 0 || blockedOutput.m != 0) {
		fprintf(stderr, "FAIL: VLV legacy PLL dispatcher was not fail-closed\\n");
		sVlvFailures++;
	}

	free(gInfo->shared_info);
	free(gInfo);
	if (sVlvFailures != 0) {
		fprintf(stderr, "%d ValleyView PLL test(s) failed\n", sVlvFailures);
		return 3;
	}
	return 0;
}
