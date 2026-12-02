/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_sprite_lifecycle.h"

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
	uint32 state = HASWELL_SPRITE_DISABLED;
	CHECK("disabled slot can be reserved",
		haswell_sprite_can_reserve(state));
	CHECK("begin allocation reserves the shared slot",
		haswell_sprite_begin_allocation(state)
			&& state == HASWELL_SPRITE_ALLOCATING);
	CHECK("second allocation cannot reserve an owned slot",
		!haswell_sprite_begin_allocation(state)
			&& state == HASWELL_SPRITE_ALLOCATING);
	CHECK("retirement cannot race allocation",
		!haswell_sprite_can_retire(state));

	CHECK("allocation failure rolls back before MMIO",
		haswell_sprite_abort_allocation(state, false, false)
			&& state == HASWELL_SPRITE_DISABLED);

	state = HASWELL_SPRITE_ALLOCATING;
	CHECK("owned allocation cannot be abandoned without release",
		!haswell_sprite_abort_allocation(state, true, false)
			&& state == HASWELL_SPRITE_ALLOCATING);
	CHECK("owned allocation rolls back after confirmed release",
		haswell_sprite_abort_allocation(state, true, true)
			&& state == HASWELL_SPRITE_DISABLED);

	CHECK("allocation can be reserved again",
		haswell_sprite_begin_allocation(state));
	CHECK("programming requires allocation ownership",
		haswell_sprite_begin_programming(state)
			&& state == HASWELL_SPRITE_PROGRAMMING);
	CHECK("retirement cannot race programming",
		!haswell_sprite_can_retire(state));

	CHECK("pre-MMIO programming failure releases reservation",
		haswell_sprite_fail_programming(state, false, true, true)
			&& state == HASWELL_SPRITE_DISABLED);

	state = HASWELL_SPRITE_PROGRAMMING;
	CHECK("pre-MMIO failure pins allocation if free is unconfirmed",
		haswell_sprite_fail_programming(state, false, true, false)
			&& state == HASWELL_SPRITE_PINNED);
	CHECK("unreleased allocation remains retireable",
		haswell_sprite_can_retire(state));

	// Simulate a separate test case after successful retirement.
	state = HASWELL_SPRITE_DISABLED;
	CHECK("begin second activation",
		haswell_sprite_begin_allocation(state)
			&& haswell_sprite_begin_programming(state));
	CHECK("post-MMIO failure pins the allocation",
		haswell_sprite_fail_programming(state, true, true, false)
			&& state == HASWELL_SPRITE_PINNED);
	CHECK("pinned allocation remains eligible for retirement",
		haswell_sprite_can_retire(state));

	CHECK("pinned slot cannot be reserved",
		!haswell_sprite_can_reserve(state));
	state = HASWELL_SPRITE_PROGRAMMING;
	CHECK("only programming state can publish active",
		haswell_sprite_publish_active(state)
			&& state == HASWELL_SPRITE_ACTIVE);
	CHECK("active sprite can be retired",
		haswell_sprite_can_retire(state));

	state = HASWELL_SPRITE_DISABLING;
	CHECK("disabling sprite remains retireable",
		haswell_sprite_can_retire(state));
	CHECK("disabled state cannot be retired",
		!haswell_sprite_can_retire(HASWELL_SPRITE_DISABLED));

	if (sFailures != 0) {
		printf("%ld Haswell sprite lifecycle test(s) failed\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell sprite lifecycle tests passed\n");
	return 0;
}
