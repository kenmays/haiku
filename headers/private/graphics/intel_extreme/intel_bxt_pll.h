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
		|| parameters->m2_integer == 0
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


#endif // INTEL_BXT_PLL_H
