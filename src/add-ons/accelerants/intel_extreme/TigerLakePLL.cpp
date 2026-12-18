/*
 * Copyright 2024, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "TigerLakePLL.h"

#include "accelerant.h"
#include "accelerant_protos.h"

#include <math.h>


#undef TRACE
#define TRACE_PLL
#ifdef TRACE_PLL
#   define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#   define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


/**
 * Compute the best PLL parameters for a given symbol clock frequency for a DVI or HDMI port.
 *
 * This is the algorithm documented in Intel Documentation: IHD-OS-TGL-Vol 12-12.21, page 182
 *
 * The clock generation on Tiger Lake is in two steps: first, a DCO generates a fractional
 * multiplication of the reference clock (in the GHz range). Then, 3 dividers bring this back into
 * the symbol clock frequency range.
 *
 * Reference clock (24 or 19.2MHz, as defined in DSSM Reference Frequency register)
 *             ||
 *             vv
 * DCO (multiply by non-integer value defined in DPLL_CFGCR0 register)
 *             ||
 *             vv
 * "DCO frequency" in the range 7998 - 10000 MHz
 *             ||
 *             vv
 * Divide by P, Q, and K
 *             ||
 *             vv
 * AFE clock (PLL output)
 *             ||
 *             vv
 * Divide by 5 (fixed)
 *             ||
 *             vv
 * Symbol clock (same as Pixel clock for 24-bit RGB)
 *
 * The algorithm to configure this is:
 * - Iterate over all allowed values for the divider obtained by P, Q and K
 * - Determine the one that results in the DCO frequency being as close as possible to 8999MHz
 * - Compute the corresponding values for P, Q and K and the DCO multiplier
 *
 * Since the DCO is a fractional multiplier (it can multiply by non-integer values), it will always
 * be possible to set the DCO to a "close enough" value in its available range. The only constraint
 * is getting it as close as possible to the midpoint (8999MHz), and at least have it in the
 * allowed range (7998 to 10000MHz). If this is not possible (too low or too high pixel clock), a
 * different video mode or setup will be needed (for example, enable dual link DVI to divide the
 * clock by two).
 *
 * This also means that this algorithm is independant of the initial reference frequency: there
 * will always be a way to setup the DCO so that it outputs the frequency computed here, no matter
 * what the input clock is.
 *
 * Unlinke in previous hardware generations, there is no need to satisfy multiple constraints at
 * the same time because of several stages of dividers and multipliers each with their own
 * frequency range.
 *
 * DCO multiplier = DCO integer + DCO fraction / 2^15
 * Symbol clock frequency = DCO multiplier * RefFreq in MHz / (5 * Pdiv * Qdiv * Kdiv)
 *
 * The symbol clock is the clock of the DVI/HDMI port. It defines how much time is needed to send
 * one "symbol", which corresponds to 8 bits of useful data for each channel (Red, Green and Blue).
 *
 * In our case (8 bit RGB videomode), the symbol clock is equal to the pixel rate. It would need
 * to be adjusted for 10 and 12-bit modes (more bits per pixel) as well as for YUV420 modes (the U
 * and V parts are sent only for some pixels, reducing the total bandwidth).
 *
 * @param[in] freq Desired symbol clock frequency in kHz
 * @param[out] Pdiv, Qdiv, Kdiv: dividers for the PLL
 * @param[out] bestdco Required DCO frequency, in the range 7998 to 10000, in MHz
 */
bool
ComputeHdmiDpll(int freq, int* Pdiv, int* Qdiv, int* Kdiv, float* bestdco)
{
	if (freq <= 0 || Pdiv == NULL || Qdiv == NULL || Kdiv == NULL
			|| bestdco == NULL) {
		return false;
	}

	int bestdiv = 0;
	float dco = 0, dcocentrality = 0;
	float bestdcocentrality = 999999;

	// The allowed values for the divider depending on the allowed values for P, Q, and K:
	// - P can be 2, 3, 5 or 7
	// - K can be 1, 2, or 3
	// - Q can be 1 to 255 if K = 2. Otherwise, Q must be 1.
	// Not all possible combinations are listed here, more can be added if needed to reach lower
	// resolutions and refresh rates (probably not so interesting, this already allows to reach
	// frequencies low enough for all practical uses in a standard setup).
	const int dividerlist[] = { 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 24, 28, 30, 32, 36,
		40, 42, 44, 48, 50, 52, 54, 56, 60, 64, 66, 68, 70, 72, 76, 78, 80, 84, 88, 90, 92,
		96, 98, 100, 102, 3, 5, 7, 9, 15, 21 };
	const float dcomin = 7998;
	const float dcomax = 10000;
	const float dcomid = (dcomin + dcomax) / 2;

	// Keep the fractional kHz component; integer division here can
	// select a measurably incorrect DCO setting for common pixel clocks.
	float afeclk = (5.0f * freq) / 1000.0f;

	for (size_t i = 0; i < B_COUNT_OF(dividerlist); i++) {
		int div = dividerlist[i];
		dco = afeclk * div;
		if (dco <= dcomax && dco >= dcomin) {
			dcocentrality = fabs(dco - dcomid);
			if (dcocentrality < bestdcocentrality) {
				bestdcocentrality = dcocentrality;
				bestdiv = div;
				*bestdco = dco;
			}
		}
	}

	if (bestdiv != 0) {
		// Good divider found
		if (bestdiv % 2 == 0) {
			// Divider is even
			if (bestdiv == 2) {
				*Pdiv = 2;
				*Qdiv = 1;
				*Kdiv = 1;
			} else if (bestdiv % 4 == 0) {
				*Pdiv = 2;
				*Qdiv = bestdiv / 4;
				*Kdiv = 2;
			} else if (bestdiv % 6 == 0) {
				*Pdiv = 3;
				*Qdiv = bestdiv / 6;
				*Kdiv = 2;
			} else if (bestdiv % 5 == 0) {
				*Pdiv = 5;
				*Qdiv = bestdiv / 10;
				*Kdiv = 2;
			} else if (bestdiv % 14 == 0) {
				*Pdiv = 7;
				*Qdiv = bestdiv / 14;
				*Kdiv = 2;
			}
		} else {
			// Divider is odd
			if (bestdiv == 3 || bestdiv == 5 || bestdiv == 7) {
				*Pdiv = bestdiv;
				*Qdiv = 1;
				*Kdiv = 1;
			} else {
				// Divider is 9, 15, or 21
				*Pdiv = bestdiv / 3;
				*Qdiv = 1;
				*Kdiv = 3;
			}
		}

		// SUCCESS
		return true;
	} else {
		// No good divider found
		// FAIL, try a different frequency (different video mode)
		return false;
	}
}


/*! In the case of DisplayPort, the interface between the computer and the display is not just a
 * stream of pixels, but instead a packetized link. This means the interface does not need to be
 * running in sync with the pixel clock. Instead, a selection of well-defined frequencies are used.
 *
 * This also would allow to use a "spread spectrum" clock, reducing interferences without degrading
 * picture quality.
 *
 * The current supported profile is HBR (2.7 Gbit/s). Intel's Tiger Lake PRM Vol. 12,
 * "DisplayPort Mode PLL Values", specifies a 8.1 GHz DCO for this rate, with P=3,
 * K=2, and Q disabled. Higher rates require selecting their own PRM table entries
 * and completing the corresponding DisplayPort link-training sequence.
 */
bool
ComputeDisplayPortDpll(uint32 linkRateKHz, uint32 referenceFrequencyKHz,
	int* Pdiv, int* Qdiv, int* Kdiv, float* bestdco)
{
	if (Pdiv == NULL || Qdiv == NULL || Kdiv == NULL || bestdco == NULL)
		return false;

	// Tiger Lake PRM Vol. 12, "DisplayPort Mode PLL Values", pp. 177-178.
	// The 38.4 MHz reference is internally divided by two, so the table's
	// 19.2 MHz profile also applies. Reject unknown reference configurations
	// rather than programming a PLL from an assumed clock.
	if (referenceFrequencyKHz == 38400)
		referenceFrequencyKHz = 19200;
	if (referenceFrequencyKHz != 19200 && referenceFrequencyKHz != 24000)
		return false;

	// The PRM lists DCO/divider settings for each supported DP link rate.
	// DCO is in MHz; Qdiv=1 with Kdiv=2 means Q division is disabled.
	struct dp_pll_profile {
		uint32 linkRateKHz;
		int p;
		int q;
		int k;
		float dcoMHz;
	};
	static const dp_pll_profile profiles[] = {
		{ 1620000, 5, 1, 2, 8100.0f },
		{ 2160000, 2, 2, 2, 8640.0f },
		{ 2700000, 3, 1, 2, 8100.0f },
		{ 3240000, 5, 1, 1, 9720.0f },
		{ 4320000, 2, 1, 2, 8640.0f },
		{ 5400000, 3, 1, 1, 8100.0f },
		{ 6480000, 3, 1, 1, 9720.0f },
		{ 8100000, 2, 1, 1, 8100.0f }
	};

	for (size_t i = 0; i < B_COUNT_OF(profiles); i++) {
		if (profiles[i].linkRateKHz != linkRateKHz)
			continue;

		*Pdiv = profiles[i].p;
		*Qdiv = profiles[i].q;
		*Kdiv = profiles[i].k;
		*bestdco = profiles[i].dcoMHz;
		return true;
	}

	return false;
}


/*! Actually program the computed values (from the functions above) into the PLL, and start it.
 *
 * TODO: detect if the PLL is already running at the right frequency, and in that case, skip
 * reprogramming it altogether. In the case of DisplayPort, most often there is no need to change
 * anything once the clock has been initially set.
 */
// DPLL status transitions are hardware handshakes. Never let a failed or
// partially initialized display block hang the accelerant indefinitely.
static bool
wait_for_dpll_state(uint32 registerAddress, uint32 mask, uint32 expected,
	uint32 timeoutUs)
{
	for (uint32 elapsedUs = 0; elapsedUs < timeoutUs; elapsedUs++) {
		if ((read32(registerAddress) & mask) == expected)
			return true;
		spin(1);
	}

	return false;
}


status_t
ProgramPLL(int which, int Pdiv, int Qdiv, int Kdiv, float dco)
{
	// Set up the registers for PLL access for the requested PLL
	uint32 DPLL_CFGCR0;
	uint32 DPLL_CFGCR1;
	uint32 DPLL_ENABLE;
	uint32 DPLL_SPREAD_SPECTRUM;

	switch (which) {
		case 0:
			DPLL_ENABLE = TGL_DPLL0_ENABLE;
			DPLL_SPREAD_SPECTRUM = TGL_DPLL0_SPREAD_SPECTRUM;
			DPLL_CFGCR0 = TGL_DPLL0_CFGCR0;
			DPLL_CFGCR1 = TGL_DPLL0_CFGCR1;
			break;
		case 1:
			DPLL_ENABLE = TGL_DPLL1_ENABLE;
			DPLL_SPREAD_SPECTRUM = TGL_DPLL1_SPREAD_SPECTRUM;
			DPLL_CFGCR0 = TGL_DPLL1_CFGCR0;
			DPLL_CFGCR1 = TGL_DPLL1_CFGCR1;
			break;
		case 4:
			DPLL_ENABLE = TGL_DPLL4_ENABLE;
			DPLL_SPREAD_SPECTRUM = TGL_DPLL4_SPREAD_SPECTRUM;
			DPLL_CFGCR0 = TGL_DPLL4_CFGCR0;
			DPLL_CFGCR1 = TGL_DPLL4_CFGCR1;
			break;
		default:
			return B_BAD_VALUE;
	}

	// Validate the complete request before touching a live display PLL.
	if (Pdiv != 2 && Pdiv != 3 && Pdiv != 5 && Pdiv != 7)
		return B_BAD_VALUE;
	if (Kdiv < 1 || Kdiv > 3 || Qdiv < 1 || Qdiv > 255
			|| !isfinite(dco) || dco < 7998.0f || dco > 10000.0f) {
		return B_BAD_VALUE;
	}

	// Find the reference frequency (24 or 19.2MHz).
	int ref_khz = gInfo->shared_info->pll_info.reference_frequency;
	if (ref_khz == 38400)
		ref_khz = 19200;
	if (ref_khz != 19200 && ref_khz != 24000)
		return B_BAD_VALUE;

	float ref = ref_khz / 1000.0f;

	// Compute the DCO divider integer and fractional parts
	uint32 dco_int = (uint32)floorf(dco / ref);
	uint32 dco_frac = (uint32)ceilf((dco / ref - dco_int) * (1 << 15));
	// Rounding the fractional field upward can carry into the integer field.
	if (dco_frac >= (1u << 15)) {
		dco_int++;
		dco_frac = 0;
	}

	int32 dco_reg = dco_int | (dco_frac << TGL_DPLL_DCO_FRACTION_SHIFT);

	int32 dividers = 0;
	switch (Pdiv) {
		case 2:
			dividers |= TGL_DPLL_PDIV_2;
			break;
		case 3:
			dividers |= TGL_DPLL_PDIV_3;
			break;
		case 5:
			dividers |= TGL_DPLL_PDIV_5;
			break;
		case 7:
			dividers |= TGL_DPLL_PDIV_7;
			break;
		default:
			return B_BAD_VALUE;
	}
	switch (Kdiv) {
		case 1:
			dividers |= TGL_DPLL_KDIV_1;
			break;
		case 2:
			dividers |= TGL_DPLL_KDIV_2;
			break;
		case 3:
			dividers |= TGL_DPLL_KDIV_3;
			break;
		default:
			return B_BAD_VALUE;
	}
	if (Qdiv != 1)
		dividers |= (Qdiv << TGL_DPLL_QDIV_RATIO_SHIFT) | TGL_DPLL_QDIV_ENABLE;

	int32 initialState = read32(DPLL_ENABLE);
	TRACE("DPLL_ENABLE(%" B_PRIx32 ") initial value = %" B_PRIx32 "\n", DPLL_ENABLE, initialState);

	if (initialState & TGL_DPLL_LOCK) {
		int32 oldDCO = read32(DPLL_CFGCR0);
		int32 oldDividers = read32(DPLL_CFGCR1);
		TRACE("DPLL already locked, checking current settings: DCO %" B_PRIx32 " -> %" B_PRIx32
				", dividers %" B_PRIx32 " -> %" B_PRIx32 "\n",
			oldDCO, dco_reg, oldDividers, dividers);

		if ((oldDCO == dco_reg) && (oldDividers == dividers)) {
			TRACE("DPLL already configured at the right frequency, no changes needed\n");
			return B_OK;
		}

		// The PRM requires the DDI clock to be turned off before disabling a
		// PLL. This routine has no port ownership/clock-routing context, so it
		// must never reprogram a locked PLL behind an active DDI.
		return B_NOT_SUPPORTED;
	}

	// Do not take over a PLL that is powered, enabled, or in transition.
	// The port's firmware configuration remains untouched in that case.
	if ((initialState & (TGL_DPLL_ENABLE | TGL_DPLL_POWER_ENABLE
			| TGL_DPLL_POWER_STATE)) != 0) {
		return B_NOT_SUPPORTED;
	}

	// The 270 MHz HBR profile does not require a voltage increase. Higher
	// DDI clocks must complete the PRM's GT mailbox request before any PLL
	// programming. Keep the post-change request at Level 3 (maximum) until
	// every active DDI clock can be enumerated reliably.
	float symbolClockMHz = dco / (5.0f * Pdiv * Qdiv * Kdiv);
	if (!isfinite(symbolClockMHz) || symbolClockMHz <= 0
			|| symbolClockMHz > 594.0f) {
		return B_NOT_SUPPORTED;
	}
	bool voltageChange = symbolClockMHz > 270.0f;

	// Enable PLL power. The PRM says the power-state acknowledgement should
	// complete immediately; use a conservative 10 us software timeout.
	write32(DPLL_ENABLE, read32(DPLL_ENABLE) | TGL_DPLL_POWER_ENABLE);
	if (!wait_for_dpll_state(DPLL_ENABLE, TGL_DPLL_POWER_STATE,
			TGL_DPLL_POWER_STATE, 10)) {
		ERROR("Timed out waiting for DPLL %d power-up\n", which);
		write32(DPLL_ENABLE, read32(DPLL_ENABLE) & ~TGL_DPLL_POWER_ENABLE);
		read32(DPLL_ENABLE);
		return B_TIMED_OUT;
	}
	TRACE("PLL is powered on\n");

	// Deactivate spread spectrum
	write32(DPLL_SPREAD_SPECTRUM, read32(DPLL_SPREAD_SPECTRUM) & ~TGL_DPLL_SSC_ENABLE);

	// Configure DCO
	write32(DPLL_CFGCR0, dco_reg);

	// Configure dividers
	write32(DPLL_CFGCR1, dividers);
	TRACE("DFGCR0(%" B_PRIx32 ") = %" B_PRIx32 ", CFGCR1(%" B_PRIx32 ") = %" B_PRIx32
			" (int = %" B_PRId32 ", frac = %" B_PRId32 ")\n", DPLL_CFGCR0, dco_reg,
		DPLL_CFGCR1, dividers, dco_int, dco_frac);

	// Read to make sure all writes are flushed to the hardware.
	read32(DPLL_CFGCR1);

	// Intel Tiger Lake PRM Vol. 12, page 183: raise display voltage after
	// programming DPLL_CFGCR0/1 but before enabling the PLL.
	if (voltageChange) {
		status_t voltageStatus
			= intel_tgl_request_display_voltage_before_frequency_change();
		if (voltageStatus != B_OK) {
			ERROR("Timed out requesting maximum display voltage before DPLL %d\n",
				which);
			write32(DPLL_ENABLE,
				read32(DPLL_ENABLE) & ~TGL_DPLL_POWER_ENABLE);
			read32(DPLL_ENABLE);
			return voltageStatus;
		}
	}

	// Enable PLL
	write32(DPLL_ENABLE, read32(DPLL_ENABLE) | TGL_DPLL_ENABLE);
	TRACE("DPLL_ENABLE(%" B_PRIx32 ") = %" B_PRIx32 "\n", DPLL_ENABLE, read32(DPLL_ENABLE));

	// Wait for the PLL lock acknowledgement. On timeout, leave the PLL
	// disabled so callers can retain the firmware-configured display path.
	if (!wait_for_dpll_state(DPLL_ENABLE, TGL_DPLL_LOCK, TGL_DPLL_LOCK, 50)) {
		ERROR("Timed out waiting for DPLL %d to lock\n", which);
		write32(DPLL_ENABLE, read32(DPLL_ENABLE) & ~TGL_DPLL_ENABLE);
		if (wait_for_dpll_state(DPLL_ENABLE, TGL_DPLL_LOCK, 0, 1)) {
			write32(DPLL_ENABLE,
				read32(DPLL_ENABLE) & ~TGL_DPLL_POWER_ENABLE);
			read32(DPLL_ENABLE);
			wait_for_dpll_state(DPLL_ENABLE, TGL_DPLL_POWER_STATE, 0, 10);
		}
		return B_TIMED_OUT;
	}
	TRACE("PLL is locked\n");

	if (voltageChange) {
		// Level 3 is conservative until the accelerant tracks every active
		// DDI's symbol clock. The power controller may retain a higher voltage
		// requested by another system-agent client.
		status_t voltageStatus
			= intel_tgl_request_display_voltage_after_frequency_change(3);
		if (voltageStatus != B_OK) {
			ERROR("Could not submit post-DPLL voltage request; maximum voltage remains requested\n");
		}
	}

	return B_OK;
}
