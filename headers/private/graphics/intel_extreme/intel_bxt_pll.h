/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Read-only Broxton/Apollo Lake DisplayPort port-PLL parameter selection.
 */
#ifndef INTEL_BXT_PLL_H
#define INTEL_BXT_PLL_H

#include <SupportDefs.h>


struct intel_bxt_dp_pll_parameters {
	uint32 p1;
	uint32 p2;
	uint32 m2_integer;
	uint32 m2_fraction;
	uint32 n;
	uint32 vco_khz;
	uint32 proportional_coefficient;
	uint32 integral_coefficient;
	uint32 gain_control;
	uint32 target_count;
	uint32 lane_stagger;
	bool m2_fraction_enabled;
};


static inline bool
intel_bxt_dp_pll_parameters_are_valid(uint32 linkRateKHz,
	const intel_bxt_dp_pll_parameters* parameters)
{
	if (parameters == NULL || linkRateKHz == 0
		|| parameters->n != 1
		|| parameters->p1 < 2 || parameters->p1 > 4
		|| parameters->p2 < 1 || parameters->p2 > 2
		|| parameters->m2_integer == 0 || parameters->m2_integer > 255
		|| parameters->n > 15
		|| parameters->proportional_coefficient > 15
		|| parameters->integral_coefficient > 31
		|| parameters->gain_control > 7 || parameters->target_count > 1023
		|| parameters->m2_fraction >= (1UL << 22)
		|| parameters->m2_fraction_enabled
			!= (parameters->m2_fraction != 0))
		return false;

	// Bound p2 above before multiplying, then widen the calculation so an
	// untrusted link rate cannot wrap the VCO check in 32-bit arithmetic.
	uint64 expectedVco = (uint64)linkRateKHz * 5 * parameters->p1
		* parameters->p2;
	if (expectedVco < 4800000 || expectedVco > 6700000
		|| parameters->vco_khz != expectedVco)
		return false;

	if (expectedVco >= 6200000) {
		if (parameters->proportional_coefficient != 4
			|| parameters->integral_coefficient != 9
			|| parameters->gain_control != 3
			|| parameters->target_count != 8)
			return false;
	} else if ((expectedVco > 5400000 && expectedVco < 6200000)
		|| (expectedVco >= 4800000 && expectedVco < 5400000)) {
		if (parameters->proportional_coefficient != 5
			|| parameters->integral_coefficient != 11
			|| parameters->gain_control != 3
			|| parameters->target_count != 9)
			return false;
	} else if (expectedVco == 5400000) {
		if (parameters->proportional_coefficient != 3
			|| parameters->integral_coefficient != 8
			|| parameters->gain_control != 1
			|| parameters->target_count != 9)
			return false;
	} else
		return false;

	uint32 expectedLaneStagger = linkRateKHz > 270000 ? 0x18
		: linkRateKHz > 135000 ? 0x0d
		: linkRateKHz > 67000 ? 0x07
		: linkRateKHz > 33000 ? 0x04 : 0x02;
	return parameters->lane_stagger == expectedLaneStagger;
}


static inline bool
intel_bxt_dp_pll_parameters_for_link_rate(uint32 linkRateKHz,
	intel_bxt_dp_pll_parameters* _parameters)
{
	if (_parameters == NULL)
		return false;

	// Values are the BXT DP/eDP link-rate presets used by the i915
	// BXT PLL implementation. Unknown rates must not inherit a preset.
	static const intel_bxt_dp_pll_parameters presets[] = {
		{4, 2, 32, 1677722, 1, 6480000, 4, 9, 3, 8, 0x0d, true},
		{4, 1, 27, 0, 1, 5400000, 3, 8, 1, 9, 0x0d, false},
		{2, 1, 27, 0, 1, 5400000, 3, 8, 1, 9, 0x18, false},
		{3, 2, 32, 1677722, 1, 6480000, 4, 9, 3, 8, 0x0d, true},
		{4, 1, 24, 1258291, 1, 4860000, 5, 11, 3, 9, 0x0d, true},
		{4, 1, 32, 1677722, 1, 6480000, 4, 9, 3, 8, 0x18, true},
		{3, 1, 32, 1677722, 1, 6480000, 4, 9, 3, 8, 0x18, true}
	};
	static const uint32 linkRates[] = {
		162000, 270000, 540000, 216000, 243000, 324000, 432000
	};

	for (uint32 i = 0; i < sizeof(linkRates) / sizeof(linkRates[0]); i++) {
		if (linkRates[i] != linkRateKHz)
			continue;

		if (!intel_bxt_dp_pll_parameters_are_valid(linkRateKHz,
				&presets[i]))
			return false;

		*_parameters = presets[i];
		return true;
	}

	return false;
}


// Broxton HDMI/TMDS uses a searched fractional PLL configuration, not the
// fixed DP/eDP link-rate presets above. All clock values are in kHz.
struct intel_bxt_hdmi_pll_parameters {
	uint32 p1;
	uint32 p2;
	uint32 m1;
	uint32 n;
	uint32 m2; // 22-bit fixed-point value, as consumed by BXT PLL logic.
	uint32 vco_khz;
	uint32 dot_khz;
	uint32 error_ppm;
};


static inline uint64
intel_bxt_div_round_closest_u64(uint64 numerator, uint64 denominator)
{
	return (numerator + denominator / 2) / denominator;
}


static inline bool
intel_bxt_hdmi_pll_parameters_for_dot_clock(uint32 targetKHz,
	intel_bxt_hdmi_pll_parameters* _parameters)
{
	if (_parameters == NULL || targetKHz < 25000 || targetKHz > 594000)
		return false;

	// Match the BXT limits and search order in i915's intel_limits_bxt
	// and chv_find_best_dpll(): 100 MHz refclk, N=1, M1=2,
	// P1=2..4, P2=1..20, and a 22-bit fractional M2.
	const uint32 refClockKHz = 100000;
	const uint32 n = 1;
	const uint32 m1 = 2;
	const uint64 fractionalUnit = 1ULL << 22;
	const uint64 minM2 = 2 * fractionalUnit;
	const uint64 maxM2 = 255 * fractionalUnit;

	intel_bxt_hdmi_pll_parameters best = {};
	uint32 bestErrorPpm = 1000000;
	bool found = false;

	for (int32 p1 = 4; p1 >= 2; p1--) {
		for (int32 p2 = 20; p2 >= 1;
				p2 -= p2 > 10 ? 2 : 1) {
			uint32 p = p1 * p2 * 5;
			uint64 numerator = (uint64)targetKHz * p * fractionalUnit;
			uint64 denominator = (uint64)refClockKHz * m1;
			uint64 m2 = intel_bxt_div_round_closest_u64(numerator,
				denominator);
			if (m2 < minM2 || m2 > maxM2
				|| m2 > 0x7fffffffULL / m1)
				continue;

			uint64 vco = intel_bxt_div_round_closest_u64(
				(uint64)refClockKHz * m1 * m2, n * fractionalUnit);
			uint32 dot = (uint32)intel_bxt_div_round_closest_u64(vco, p);
			if (vco < 4800000 || vco > 6700000
				|| dot < 25000 || dot > 594000)
				continue;

			uint32 difference = dot > targetKHz
				? dot - targetKHz : targetKHz - dot;
			uint32 errorPpm = (uint32)((uint64)difference * 1000000
				/ targetKHz);

			// i915 prefers a larger post-divider when its error is
			// below 100 ppm; otherwise it requires a 10 ppm improvement.
			uint32 selectedError = errorPpm;
			bool better = false;
			if (errorPpm < 100 && (!found || p > best.p1 * best.p2 * 5)) {
				selectedError = 0;
				better = true;
			} else if (errorPpm + 10 < bestErrorPpm) {
				better = true;
			}

			if (!better)
				continue;

			best.p1 = p1;
			best.p2 = p2;
			best.m1 = m1;
			best.n = n;
			best.m2 = (uint32)m2;
			best.vco_khz = (uint32)vco;
			best.dot_khz = dot;
			best.error_ppm = errorPpm;
			bestErrorPpm = selectedError;
			found = true;
		}
	}

	if (!found)
		return false;

	*_parameters = best;
	return true;
}


// Read-only port configuration shared by the future BXT modeset path.
// Broxton has a dedicated port PLL for each of ports A, B and C.
enum intel_bxt_port_pll_protocol {
	INTEL_BXT_PORT_PLL_DP,
	INTEL_BXT_PORT_PLL_HDMI
};


struct intel_bxt_port_pll_configuration {
	uint32 port;
	intel_bxt_port_pll_protocol protocol;
	uint32 link_rate_khz;
	uint32 requested_dot_khz;
	intel_bxt_dp_pll_parameters dp;
	intel_bxt_hdmi_pll_parameters hdmi;
};


// BXT DPIO PLL register state. Values are masked/shifted register fields,
// not MMIO addresses; the caller must preserve unrelated register bits.
struct intel_bxt_port_pll_register_state {
	uint32 ebb0;
	uint32 ebb4;
	uint32 pll0;
	uint32 pll1;
	uint32 pll2;
	uint32 pll3;
	uint32 pll6;
	uint32 pll8;
	uint32 pll9;
	uint32 pll10;
	uint32 pcsdw12;
};


static inline bool
intel_bxt_port_pll_register_state_for_configuration(
	const intel_bxt_port_pll_configuration* configuration,
	intel_bxt_port_pll_register_state* _state)
{
	if (_state == NULL
		|| !intel_bxt_port_pll_configuration_is_valid(configuration))
		return false;

	uint32 p1;
	uint32 p2;
	uint32 m2Integer;
	uint32 m2Fraction;
	uint32 n;
	uint32 proportionalCoefficient;
	uint32 integralCoefficient;
	uint32 gainControl;
	uint32 targetCount;
	uint32 laneStagger;

	if (configuration->protocol == INTEL_BXT_PORT_PLL_DP) {
		const intel_bxt_dp_pll_parameters& dp = configuration->dp;
		p1 = dp.p1;
		p2 = dp.p2;
		m2Integer = dp.m2_integer;
		m2Fraction = dp.m2_fraction;
		n = dp.n;
		proportionalCoefficient = dp.proportional_coefficient;
		integralCoefficient = dp.integral_coefficient;
		gainControl = dp.gain_control;
		targetCount = dp.target_count;
		laneStagger = dp.lane_stagger;
	} else {
		const intel_bxt_hdmi_pll_parameters& hdmi = configuration->hdmi;
		p1 = hdmi.p1;
		p2 = hdmi.p2;
		m2Integer = hdmi.m2 >> 22;
		m2Fraction = hdmi.m2 & 0x3fffff;
		n = hdmi.n;
		if (hdmi.vco_khz >= 6200000) {
			proportionalCoefficient = 4;
			integralCoefficient = 9;
			gainControl = 3;
			targetCount = 8;
		} else if (hdmi.vco_khz > 5400000
			|| hdmi.vco_khz < 5400000) {
			proportionalCoefficient = 5;
			integralCoefficient = 11;
			gainControl = 3;
			targetCount = 9;
		} else {
			proportionalCoefficient = 3;
			integralCoefficient = 8;
			gainControl = 1;
			targetCount = 9;
		}
		laneStagger = configuration->requested_dot_khz > 270000
			? 0x18 : configuration->requested_dot_khz > 135000
			? 0x0d : configuration->requested_dot_khz > 67000
			? 0x07 : configuration->requested_dot_khz > 33000
			? 0x04 : 0x02;
	}

	// Field layouts match the BXT DPIO register definitions used by i915.
	intel_bxt_port_pll_register_state state = {};
	state.ebb0 = (p1 << 13) | (p2 << 8);
	state.ebb4 = 1UL << 13; // PORT_PLL_10BIT_CLK_ENABLE
	state.pll0 = m2Integer & 0xff;
	state.pll1 = (n & 0x0f) << 8;
	state.pll2 = m2Fraction & 0x3fffff;
	state.pll3 = m2Fraction != 0 ? 1UL << 16 : 0;
	state.pll6 = (proportionalCoefficient & 0x0f)
		| ((integralCoefficient & 0x1f) << 8)
		| ((gainControl & 0x07) << 16);
	state.pll8 = targetCount & 0x3ff;
	state.pll9 = 5UL << 1; // PORT_PLL_LOCK_THRESHOLD(5)
	state.pll10 = (1UL << 27) | (15UL << 10);
	state.pcsdw12 = (1UL << 6) | (laneStagger & 0x1f);

	*_state = state;
	return true;
}


// DPIO topology differs between Broxton and Gemini Lake. Port values use
// the configuration convention above: A=1, B=2, C=3.
enum intel_bxt_dpio_phy {
	INTEL_BXT_DPIO_PHY0 = 0,
	INTEL_BXT_DPIO_PHY1 = 1,
	INTEL_BXT_DPIO_PHY2 = 2
};


struct intel_bxt_port_phy_channel {
	uint32 port;
	intel_bxt_dpio_phy phy;
	uint32 channel;
	uint32 power_request_mask;
	bool dual_channel_phy;
};


// BXT: PHY0 CH0=B, CH1=C; PHY1 CH0=A. GLK: one channel
// per PHY, with B on PHY0, A on PHY1 and C on PHY2.
static inline bool
intel_bxt_port_phy_channel_for_port(bool geminiLake, uint32 port,
	intel_bxt_port_phy_channel* _mapping)
{
	if (_mapping == NULL || port < 1 || port > 3)
		return false;

	intel_bxt_port_phy_channel mapping = {};
	mapping.port = port;
	if (!geminiLake) {
		if (port == 1) {
			mapping.phy = INTEL_BXT_DPIO_PHY1;
			mapping.channel = 0;
			mapping.power_request_mask = 1UL << 1;
		} else {
			mapping.phy = INTEL_BXT_DPIO_PHY0;
			mapping.channel = port == 2 ? 0 : 1;
			mapping.power_request_mask = 1UL << 0;
			mapping.dual_channel_phy = true;
		}
	} else {
		mapping.phy = port == 1 ? INTEL_BXT_DPIO_PHY1
			: port == 2 ? INTEL_BXT_DPIO_PHY0 : INTEL_BXT_DPIO_PHY2;
		mapping.channel = 0;
		mapping.power_request_mask = port == 1 ? 1UL << 3
			: port == 2 ? 1UL << 0 : 1UL << 1;
	}

	*_mapping = mapping;
	return true;
}


// BXT/GLK PHY readiness is a three-part hardware condition. A power
// request alone is insufficient: CL1CM_DW0 reports power-good only after
// the PHY has settled (and its reserved bit has returned to zero), and the
// family control register must show common reset deasserted. The caller
// supplies values read from the selected PHY's MMIO registers; this helper
// performs no register access or power sequencing.
static inline bool
intel_bxt_dpio_phy_is_ready(
	const intel_bxt_port_phy_channel* mapping, uint32 powerControl,
	uint32 cl1cmDw0, uint32 phyControlFamily)
{
	const uint32 phyPowerGood = 1UL << 16;
	const uint32 phyReserved = 1UL << 7;
	const uint32 commonResetDisable = 1UL << 31;

	if (mapping == NULL || mapping->port < 1 || mapping->port > 3
		|| mapping->phy < INTEL_BXT_DPIO_PHY0
		|| mapping->phy > INTEL_BXT_DPIO_PHY2
		|| mapping->power_request_mask == 0)
		return false;

	if ((powerControl & mapping->power_request_mask)
		!= mapping->power_request_mask)
		return false;

	if ((cl1cmDw0 & (phyPowerGood | phyReserved)) != phyPowerGood)
		return false;

	return (phyControlFamily & commonResetDisable) != 0;
}


// Raw register values supplied by the caller after resolving the BXT PHY/channel
// and while the PLL power domain is held. This layer performs no MMIO.
struct intel_bxt_port_pll_raw_register_state {
	uint32 ebb0;
	uint32 ebb4;
	uint32 pll0;
	uint32 pll1;
	uint32 pll2;
	uint32 pll3;
	uint32 pll6;
	uint32 pll8;
	uint32 pll9;
	uint32 pll10;
	uint32 pcsdw12;
};


struct intel_bxt_port_pll_readback_status {
	bool enabled;
	bool locked;
};


// BXT PORT_PLL_ENABLE status and DPIO field masks, matching i915's
// BXT register definitions. Reserved and unrelated bits are discarded.
static inline bool
intel_bxt_port_pll_readback_capture(
	const intel_bxt_port_pll_raw_register_state* raw,
	uint32 portPllControl, bool pllPowerDomainEnabled,
	intel_bxt_port_pll_register_state* _state,
	intel_bxt_port_pll_readback_status* _status)
{
	if (raw == NULL || _state == NULL || _status == NULL
		|| !pllPowerDomainEnabled)
		return false;

	intel_bxt_port_pll_readback_status status = {
		(portPllControl & (1UL << 31)) != 0,
		(portPllControl & (1UL << 30)) != 0
	};
	if (!status.enabled)
		return false;

	intel_bxt_port_pll_register_state state = {};
	state.ebb0 = raw->ebb0 & ((0x07UL << 13) | (0x1fUL << 8));
	state.ebb4 = raw->ebb4 & (1UL << 13);
	state.pll0 = raw->pll0 & 0xff;
	state.pll1 = raw->pll1 & (0x0fUL << 8);
	state.pll2 = raw->pll2 & 0x3fffff;
	state.pll3 = raw->pll3 & (1UL << 16);
	state.pll6 = raw->pll6 & (0x0fUL | (0x1fUL << 8)
		| (0x07UL << 16));
	state.pll8 = raw->pll8 & 0x3ff;
	state.pll9 = raw->pll9 & (0x07UL << 1);
	state.pll10 = raw->pll10 & ((1UL << 27) | (0x0fUL << 10));
	state.pcsdw12 = raw->pcsdw12 & ((1UL << 6) | 0x1f);

	*_state = state;
	*_status = status;
	return true;
}


// Bit assignments returned by the readback comparison helper.
enum intel_bxt_port_pll_state_mismatch {
	INTEL_BXT_PLL_STATE_MISMATCH_EBB0 = 1UL << 0,
	INTEL_BXT_PLL_STATE_MISMATCH_EBB4 = 1UL << 1,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL0 = 1UL << 2,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL1 = 1UL << 3,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL2 = 1UL << 4,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL3 = 1UL << 5,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL6 = 1UL << 6,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL8 = 1UL << 7,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL9 = 1UL << 8,
	INTEL_BXT_PLL_STATE_MISMATCH_PLL10 = 1UL << 9,
	INTEL_BXT_PLL_STATE_MISMATCH_PCSDW12 = 1UL << 10
};


// Compare already-masked register fields. The caller is responsible for
// reading registers only while the display power domain is accessible and
// for masking each readback with the matching hardware field mask.
static inline bool
intel_bxt_port_pll_register_states_match(
	const intel_bxt_port_pll_register_state* expected,
	const intel_bxt_port_pll_register_state* actual,
	uint32* _mismatches)
{
	if (expected == NULL || actual == NULL || _mismatches == NULL)
		return false;

	uint32 mismatches = 0;
	if (expected->ebb0 != actual->ebb0)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_EBB0;
	if (expected->ebb4 != actual->ebb4)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_EBB4;
	if (expected->pll0 != actual->pll0)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL0;
	if (expected->pll1 != actual->pll1)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL1;
	if (expected->pll2 != actual->pll2)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL2;
	if (expected->pll3 != actual->pll3)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL3;
	if (expected->pll6 != actual->pll6)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL6;
	if (expected->pll8 != actual->pll8)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL8;
	if (expected->pll9 != actual->pll9)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL9;
	if (expected->pll10 != actual->pll10)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PLL10;
	if (expected->pcsdw12 != actual->pcsdw12)
		mismatches |= INTEL_BXT_PLL_STATE_MISMATCH_PCSDW12;

	*_mismatches = mismatches;
	return mismatches == 0;
}


static inline bool
intel_bxt_port_pll_configuration_is_valid(
	const intel_bxt_port_pll_configuration* configuration)
{
	if (configuration == NULL || configuration->port < 1
		|| configuration->port > 3)
		return false;

	if (configuration->protocol == INTEL_BXT_PORT_PLL_DP) {
		return configuration->link_rate_khz != 0
			&& configuration->requested_dot_khz == 0
			&& intel_bxt_dp_pll_parameters_are_valid(
				configuration->link_rate_khz, &configuration->dp);
	}

	if (configuration->protocol == INTEL_BXT_PORT_PLL_HDMI) {
		return configuration->link_rate_khz == 0
			&& configuration->requested_dot_khz >= 25000
			&& configuration->requested_dot_khz <= 594000
			&& configuration->hdmi.dot_khz >= 25000
			&& configuration->hdmi.dot_khz <= 594000
			&& configuration->hdmi.p1 >= 2
			&& configuration->hdmi.p1 <= 4
			&& configuration->hdmi.p2 >= 1
			&& configuration->hdmi.p2 <= 20
			&& (configuration->hdmi.p2 <= 10
				|| (configuration->hdmi.p2 & 1) == 0)
			&& configuration->hdmi.m1 == 2
			&& configuration->hdmi.n == 1
			&& configuration->hdmi.m2 >= (2UL << 22)
			&& configuration->hdmi.m2 <= (255UL << 22)
			&& configuration->hdmi.vco_khz >= 4800000
			&& configuration->hdmi.vco_khz <= 6700000
			&& configuration->hdmi.vco_khz
				== intel_bxt_div_round_closest_u64(200000ULL
					* configuration->hdmi.m2, 1ULL << 22)
			&& configuration->hdmi.dot_khz
				== intel_bxt_div_round_closest_u64(
					configuration->hdmi.vco_khz,
					configuration->hdmi.p1 * configuration->hdmi.p2 * 5)
			&& configuration->hdmi.error_ppm
				== ((configuration->hdmi.dot_khz
					> configuration->requested_dot_khz
					? configuration->hdmi.dot_khz
						- configuration->requested_dot_khz
					: configuration->requested_dot_khz
						- configuration->hdmi.dot_khz) * 1000000ULL)
					/ configuration->requested_dot_khz;
	}

	return false;
}


static inline bool
intel_bxt_port_pll_configuration_for_dp(uint32 port, uint32 linkRateKHz,
	intel_bxt_port_pll_configuration* _configuration)
{
	if (_configuration == NULL || port < 1 || port > 3)
		return false;

	intel_bxt_port_pll_configuration configuration = {};
	configuration.port = port;
	configuration.protocol = INTEL_BXT_PORT_PLL_DP;
	configuration.link_rate_khz = linkRateKHz;
	if (!intel_bxt_dp_pll_parameters_for_link_rate(linkRateKHz,
			&configuration.dp)
		|| !intel_bxt_port_pll_configuration_is_valid(&configuration))
		return false;

	*_configuration = configuration;
	return true;
}


static inline bool
intel_bxt_port_pll_configuration_for_hdmi(uint32 port, uint32 dotClockKHz,
	intel_bxt_port_pll_configuration* _configuration)
{
	if (_configuration == NULL || port < 1 || port > 3)
		return false;

	intel_bxt_port_pll_configuration configuration = {};
	configuration.port = port;
	configuration.protocol = INTEL_BXT_PORT_PLL_HDMI;
	configuration.requested_dot_khz = dotClockKHz;
	if (!intel_bxt_hdmi_pll_parameters_for_dot_clock(dotClockKHz,
			&configuration.hdmi)
		|| !intel_bxt_port_pll_configuration_is_valid(&configuration))
		return false;

	*_configuration = configuration;
	return true;
}


#endif // INTEL_BXT_PLL_H
