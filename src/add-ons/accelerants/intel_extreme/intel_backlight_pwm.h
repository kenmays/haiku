/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Checked PWM period calculations shared by the Intel accelerant and tests.
 */

#ifndef INTEL_BACKLIGHT_PWM_H
#define INTEL_BACKLIGHT_PWM_H

#include <SupportDefs.h>
#include <stddef.h>


/*
 * Convert a PWM clock, requested output frequency, and hardware increment
 * multiplier into the nearest representable period count.
 *
 * The multiplier is part of the hardware time-base definition on several
 * generations (for example, 32 on Gen2/3 and 128 on Gen4/PCH). Use 64-bit
 * intermediate arithmetic for the denominator and rounding addition.
 * This helper calculates a candidate only; it does not program hardware.
 */
static inline bool
intel_backlight_pwm_period_scaled(uint32 clockHz, uint32 frequencyHz,
	uint32 multiplier, uint32 maximumPeriod, uint32* period)
{
	if (period == NULL || clockHz == 0 || frequencyHz == 0
		|| frequencyHz > clockHz || multiplier == 0 || maximumPeriod == 0) {
		return false;
	}

	uint64 denominator = (uint64)frequencyHz * multiplier;
	uint64 roundedPeriod = ((uint64)clockHz + denominator / 2)
		/ denominator;
	if (roundedPeriod == 0 || roundedPeriod > maximumPeriod)
		return false;

	*period = (uint32)roundedPeriod;
	return true;
}


/* Increment-one period fields, including BXT and CNP. */
static inline bool
intel_backlight_pwm_period(uint32 clockHz, uint32 frequencyHz,
	uint32 maximumPeriod, uint32* period)
{
	return intel_backlight_pwm_period_scaled(clockHz, frequencyHz, 1,
		maximumPeriod, period);
}


/*
 * Validate a firmware-programmed legacy PWM period without second-guessing
 * its frequency from VBT. Gen2/3 expose a 15-bit period; Gen4 exposes 16.
 */
static inline bool
intel_legacy_backlight_active_period_valid(uint32 generation,
	uint32 activePeriod)
{
	if (generation < 2 || generation > 4 || activePeriod == 0)
		return false;

	uint32 maximumPeriod = generation < 4 ? 0x7fff : 0xffff;
	return activePeriod <= maximumPeriod;
}


/*
 * Convert a logical brightness count to the hardware compare count when the
 * PWM output polarity is active-low. Keep brightness policy (minimum level)
 * in logical space; apply inversion only at the hardware boundary.
 */
static inline uint32
intel_backlight_pwm_duty(uint32 logicalDuty, uint32 period, bool activeLow)
{
	if (logicalDuty > period)
		logicalDuty = period;
	return activeLow ? period - logicalDuty : logicalDuty;
}


/* Decode an active-low flag using the mask defined by that platform. */
static inline bool
intel_backlight_pwm_active_low(uint32 control, uint32 polarityMask)
{
	return (control & polarityMask) != 0;
}


/*
 * Select the one enabled controller when a platform exposes independent
 * per-pipe PWM blocks. Ambiguous (both enabled or both disabled) state must
 * not silently fall back to pipe A.
 */
static inline bool
intel_backlight_select_enabled_pipe(bool pipeAEnabled, bool pipeBEnabled,
	uint32* pipe)
{
	if (pipe == NULL || pipeAEnabled == pipeBEnabled)
		return false;

	*pipe = pipeAEnabled ? 0 : 1;
	return true;
}


/*
 * BXT's secondary PWM controller is connected through UTIL_PIN_CTL. Do not
 * reprogram this mux from a brightness callback: accept only an already
 * enabled PWM route to one of the three display pipes (A, B, or C).
 */
#define INTEL_BXT_UTIL_PIN_ENABLE       (1UL << 31)
#define INTEL_BXT_UTIL_PIN_PIPE_MASK    (3UL << 29)
#define INTEL_BXT_UTIL_PIN_MODE_MASK    (0xfUL << 24)
#define INTEL_BXT_UTIL_PIN_MODE_PWM     (1UL << 24)

static inline bool
intel_bxt_util_pin_pwm_route_valid(uint32 control)
{
	uint32 pipe = (control & INTEL_BXT_UTIL_PIN_PIPE_MASK) >> 29;
	return (control & INTEL_BXT_UTIL_PIN_ENABLE) != 0
		&& (control & INTEL_BXT_UTIL_PIN_MODE_MASK)
			== INTEL_BXT_UTIL_PIN_MODE_PWM
		&& pipe <= 2;
}


/* Convert a hardware compare count back to logical brightness space. */
static inline uint32
intel_backlight_pwm_logical_duty(uint32 hardwareDuty, uint32 period,
	bool activeLow)
{
	if (hardwareDuty > period)
		hardwareDuty = period;
	return activeLow ? period - hardwareDuty : hardwareDuty;
}


/* BXT uses a fixed 19.2 MHz PWM clock and an increment-one field. */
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


/* Gen2/Gen3: display core clock, or Pineview raw clock, divided by 32. */
static inline bool
intel_i9xx_backlight_pwm_period(uint32 clockHz, uint32 frequencyHz,
	uint32* period)
{
	// Gen2/Gen3 period is stored in the 15-bit field [31:17].
	return intel_backlight_pwm_period_scaled(clockHz, frequencyHz, 32,
		0x7fff, period);
}


/* Gen4: display core clock, or G4x raw clock, divided by 128. */
static inline bool
intel_i965_backlight_pwm_period(uint32 clockHz, uint32 frequencyHz,
	uint32* period)
{
	return intel_backlight_pwm_period_scaled(clockHz, frequencyHz, 128,
		0xffff, period);
}


/* Ironlake/Sandy Bridge/Ivy Bridge PCH PWM uses raw clock / 128. */
static inline bool
intel_pch_backlight_pwm_period(uint32 rawClockHz, uint32 frequencyHz,
	uint32* period)
{
	return intel_i965_backlight_pwm_period(rawClockHz, frequencyHz, period);
}


/* Sunrise Point: 24 MHz with increment 16, or 128 when alternate is set. */
static inline bool
intel_spt_backlight_pwm_period(uint32 frequencyHz, bool alternateIncrement,
	uint32* period)
{
	return intel_backlight_pwm_period_scaled(24000000, frequencyHz,
		alternateIncrement ? 128 : 16, 0xffff, period);
}


/*
 * Lynx Point: LPT-H uses 135 MHz, LPT-LP uses 24 MHz. The alternate increment
 * reverses the default 128 multiplier to 16.
 */
static inline bool
intel_lpt_backlight_pwm_period(bool highPerformancePch,
	uint32 frequencyHz, bool alternateIncrement, uint32* period)
{
	uint32 clockHz = highPerformancePch ? 135000000 : 24000000;
	return intel_backlight_pwm_period_scaled(clockHz, frequencyHz,
		alternateIncrement ? 16 : 128, 0xffff, period);
}


/*
 * Valley View/Cherryview clock mux:
 * mux clear selects 25 MHz (VLV) or 19.2 MHz (CHV), multiplier 16;
 * mux set selects display raw clock, multiplier 128.
 */
static inline bool
intel_vlv_backlight_pwm_period(bool cherryview, bool rawClockSelected,
	uint32 rawClockHz, uint32 frequencyHz, uint32* period)
{
	uint32 clockHz;
	uint32 multiplier;
	if (rawClockSelected) {
		clockHz = rawClockHz;
		multiplier = 128;
	} else {
		clockHz = cherryview ? 19200000 : 25000000;
		multiplier = 16;
	}

	return intel_backlight_pwm_period_scaled(clockHz, frequencyHz,
		multiplier, 0xffff, period);
}


/*
 * Pure capability policy shared by hook selection and regression tests.
 * LVDS is identified by legacy port probing; DDI/eDP requires an internal
 * DisplayPort child-device entry. Controller 1 is APL-only.
 */
static inline bool
intel_backlight_control_is_eligible(bool gotVbt, bool configValid,
	uint32 frequencyHz, bool displayDdiMethod, uint32 controller,
	bool apolloLake, bool lvdsPanel, bool hasDdi, bool internalDisplayPort)
{
	if (!gotVbt || !configValid || frequencyHz == 0 || !displayDdiMethod)
		return false;

	if (controller > 1 || (controller == 1 && !apolloLake))
		return false;

	if (lvdsPanel)
		return controller == 0;

	return hasDdi && internalDisplayPort;
}

#endif // INTEL_BACKLIGHT_PWM_H
