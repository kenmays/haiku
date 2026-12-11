/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Intel backlight PWM period calculation regression tests.
 */

#include "intel_backlight_pwm.h"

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
	uint32 period = 0;

	CHECK("BXT uses fixed 19.2 MHz clock",
		intel_bxt_backlight_pwm_period(2000, &period) && period == 9600);
	CHECK("CNP uses detected 24 MHz raw clock",
		intel_cnp_backlight_pwm_period(24000000, 2000, &period)
			&& period == 12000);
	CHECK("CNP uses detected 19.2 MHz raw clock",
		intel_cnp_backlight_pwm_period(19200000, 2000, &period)
			&& period == 9600);
	CHECK("period calculation rounds to nearest count",
		intel_backlight_pwm_period(1001, 2, 1000, &period)
			&& period == 501);
	CHECK("period calculation rounds down below half",
		intel_backlight_pwm_period(1000, 3, 1000, &period)
			&& period == 333);
	CHECK("maximum 16-bit period is accepted",
		intel_backlight_pwm_period(65535, 1, 0xffff, &period)
			&& period == 65535);
	CHECK("period above 16-bit field is rejected",
		!intel_backlight_pwm_period(65536, 1, 0xffff, &period));
	CHECK("frequency above clock is rejected",
		!intel_backlight_pwm_period(1000, 1001, 0xffff, &period));
	CHECK("zero clock is rejected",
		!intel_backlight_pwm_period(0, 1000, 0xffff, &period));
	CHECK("zero frequency is rejected",
		!intel_backlight_pwm_period(19200000, 0, 0xffff, &period));
	CHECK("zero maximum field is rejected",
		!intel_backlight_pwm_period(19200000, 1000, 0, &period));
	CHECK("null result pointer is rejected",
		!intel_backlight_pwm_period(19200000, 1000, 0xffff, NULL));
	CHECK("invalid calculation does not overwrite output",
		(period = 1234,
			!intel_backlight_pwm_period(0, 1000, 0xffff, &period)
				&& period == 1234));

	if (sFailures != 0) {
		printf("%ld Intel backlight PWM test(s) failed\\n",
			(long)sFailures);
		return 1;
	}

	printf("Intel backlight PWM period tests passed\\n");
	return 0;
}
