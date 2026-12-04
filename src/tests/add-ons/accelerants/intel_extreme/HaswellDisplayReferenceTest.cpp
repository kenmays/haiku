/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_display_reference.h"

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
	uint32 references = 0;
	CHECK("new allocation is freeable",
		haswell_display_reference_can_free(references));
	CHECK("release without a reference is rejected",
		!haswell_display_reference_release(references));
	CHECK("first display pin succeeds",
		haswell_display_reference_acquire(references) && references == 1);
	CHECK("pinned allocation cannot be freed",
		!haswell_display_reference_can_free(references));
	CHECK("second pipe can independently pin the same allocation",
		haswell_display_reference_acquire(references) && references == 2);
	CHECK("first pipe retirement leaves second reference active",
		haswell_display_reference_release(references) && references == 1
			&& !haswell_display_reference_can_free(references));
	CHECK("last pipe retirement makes allocation freeable",
		haswell_display_reference_release(references) && references == 0
			&& haswell_display_reference_can_free(references));
	CHECK("reference overflow is rejected",
		(references = 0xffffffffUL,
			!haswell_display_reference_acquire(references)
				&& references == 0xffffffffUL));

	if (sFailures != 0) {
		printf("%ld Haswell display reference test(s) failed\\n",
			(long)sFailures);
		return 1;
	}

	printf("Haswell display reference tests passed\\n");
	return 0;
}
