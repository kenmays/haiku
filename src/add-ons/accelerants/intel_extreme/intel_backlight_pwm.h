/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Checked PWM period calculations shared by the Intel accelerant and tests.
 */

#ifndef INTEL_BACKLIGHT_PWM_H
#define INTEL_BACKLIGHT_PWM_H

#include <SupportDefs.h>


/*
 * Convert a PWM clock and requested output frequency into the nearest
 * representable period count. The caller supplies the hardware field limit.
 *
 * Use 64-bit intermediate arithmetic for the rounding addition and reject
 * zero inputs, frequencies above the source clock, and periods outside the field.
 * This helper calculates a candidate only; it does not program hardware.
 */
static inline bool
intel_backlight_pwm_period(uint32 clockHz, uint32 frequencyHz,
	uint32 maximumPeriod, uint32* period)
{
	if (period == NULL || clockHz == 0 || frequencyHz == 0
		|| frequencyHz > clockHz || maximumPeriod == 0) {
		return false;
	}

	uint64 roundedPeriod = ((uint64)clockHz + frequencyHz / 2)
		/ frequencyHz;
	if (roundedPeriod == 0 || roundedPeriod > maximumPeriod)
		return false;

	*period = (uint32)roundedPeriod;
	return true;
}


/* BXT uses a fixed 19.2 MHz PWM clock. */
static inline bool
intel_bxt_backlight_pwm_period(uint32 frequencyHz, uint32* period)
{
	return intel_backlight_pwm_period(19200000, frequencyHz, 0xffff, period);
}


/* CNP and later PCH platforms use the platform's detected display raw clock. */
static inline bool
intel_cnp_backlight_pwm_period(uint32 rawClockHz, uint32 frequencyHz,
	uint32* period)
{
	return intel_backlight_pwm_period(rawClockHz, frequencyHz, 0xffff, period);
}

#endif // INTEL_BACKLIGHT_PWM_H
