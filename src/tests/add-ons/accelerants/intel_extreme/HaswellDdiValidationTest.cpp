/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_ddi_validation.h"

#include <stdio.h>

static int sFailures = 0;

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
	CHECK("four-lane HBR accepts 1080p60 RGB",
		haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 270000));
	CHECK("two-lane HBR accepts 1080p60 RGB",
		haswell_ddi_dp_bandwidth_is_valid(148500, 24, 2, 270000));
	CHECK("four-lane HBR accepts 4K30 RGB",
		haswell_ddi_dp_bandwidth_is_valid(297000, 24, 4, 270000));
	CHECK("four-lane HBR rejects 4K60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(594000, 24, 4, 270000));
	CHECK("two-lane HBR rejects 1440p60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(241500, 24, 2, 270000));
	CHECK("four-lane HBR rejects 4K30 10bpc RGB",
		!haswell_ddi_dp_bandwidth_is_valid(297000, 30, 4, 270000));
	CHECK("one-lane HBR rejects 1080p60 RGB",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 1, 270000));
	CHECK("reject unsupported three-lane Haswell encoding",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 3, 270000));
	CHECK("reject zero pixel clock",
		!haswell_ddi_dp_bandwidth_is_valid(0, 24, 4, 270000));
	CHECK("reject zero color depth",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 0, 4, 270000));
	CHECK("reject zero link clock",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 0));
	CHECK("reject link clock outside supported validation range",
		!haswell_ddi_dp_bandwidth_is_valid(148500, 24, 4, 810001));

	if (sFailures != 0) {
		printf("%d Haswell DDI validation test(s) failed\\n", sFailures);
		return 1;
	}
	printf("All Haswell DDI validation tests passed.\\n");
	return 0;
}
