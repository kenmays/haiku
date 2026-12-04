/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_power_well.h"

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
	const uint32 request = HSW_PWR_WELL_CTL_REQ(
		HASWELL_DISPLAY_POWER_WELL_INDEX);
	const uint32 state = HSW_PWR_WELL_CTL_STATE(
		HASWELL_DISPLAY_POWER_WELL_INDEX);

	CHECK("global display power-well state bit is bit 30",
		state == (1U << 30));
	CHECK("global display power-well request bit is bit 31",
		request == (1U << 31));
	CHECK("recognize powered-on display well",
		haswell_display_power_well_is_enabled(state));
	CHECK("recognize BIOS-only request as powered on",
		haswell_display_power_well_is_enabled(state | request)
			&& !haswell_display_power_well_is_requested_by_driver(
				state));
	CHECK("recognize driver-owned request",
		haswell_display_power_well_is_requested_by_driver(
			state | request));
	CHECK("reject power-well request without power state",
		!haswell_display_power_well_is_enabled(request));
	CHECK("reject powered-down well",
		!haswell_display_power_well_is_enabled(0));

	const uint32 unrelated = (1U << 29) | (1U << 12) | (1U << 4);
	CHECK("request helper sets only driver request bit",
		haswell_display_power_well_request_value(unrelated)
			== (unrelated | request));
	CHECK("request helper is idempotent",
		haswell_display_power_well_request_value(
			unrelated | request) == (unrelated | request));
	CHECK("release helper clears only driver request bit",
		haswell_display_power_well_release_value(
			unrelated | request | state) == (unrelated | state));
	CHECK("release helper preserves other power-well requests",
		haswell_display_power_well_release_value(
			unrelated | request) == unrelated);
	CHECK("access requires state bit, not request bit",
		!haswell_display_power_well_can_access(request)
			&& haswell_display_power_well_can_access(state));
	CHECK("release requires driver-owned request",
		!haswell_display_power_well_can_release(false, true, true));
	CHECK("release is blocked while any pipe is enabled",
		!haswell_display_power_well_can_release(true, false, true));
	CHECK("release is blocked while sprite fetch references remain",
		!haswell_display_power_well_can_release(true, true, false));
	CHECK("release allowed after all pipes and sprite fetches quiesce",
		haswell_display_power_well_can_release(true, true, true));

	if (sFailures != 0) {
		printf("%ld Haswell power-well test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell power-well tests passed\n");
	return 0;
}
