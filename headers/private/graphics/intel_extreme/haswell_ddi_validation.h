/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef HASWELL_DDI_VALIDATION_H
#define HASWELL_DDI_VALIDATION_H

#include <SupportDefs.h>


// DisplayPort uses 8b/10b encoding on Haswell. link_clock_khz is the
// symbol clock (for example, 270000 for HBR), so the usable payload is
// lanes * link_clock_khz * 8 bits per second-clock unit.
inline bool
haswell_ddi_dp_bandwidth_is_valid(uint32 pixel_clock_khz, uint32 bits_per_pixel,
	uint32 lanes, uint32 link_clock_khz)
{
	if (pixel_clock_khz == 0 || bits_per_pixel == 0
		|| (lanes != 1 && lanes != 2 && lanes != 4)
		|| (link_clock_khz != 162000 && link_clock_khz != 270000
			&& link_clock_khz != 540000)) {
		return false;
	}

	uint64 required = (uint64)pixel_clock_khz * bits_per_pixel;
	uint64 available = (uint64)lanes * link_clock_khz * 8;
	return required <= available;
}


// Haswell DDI clock-selection fields. These values match the register
// definitions in the Haswell display PRM and the Linux i915 HSW clock decoder.
#define HASWELL_DDI_PORT_CLK_SEL_MASK		(7u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_2700	(0u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350	(1u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_LCPLL_810	(2u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_SPLL		(3u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_WRPLL1		(4u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_WRPLL2		(5u << 29)
#define HASWELL_DDI_PORT_CLK_SEL_NONE		(7u << 29)
#define HASWELL_DDI_PLL_ENABLE			(1u << 31)
#define HASWELL_DDI_LCPLL_LOCK			(1u << 30)
#define HASWELL_DDI_SPLL_FREQ_MASK		(3u << 26)
#define HASWELL_DDI_SPLL_FREQ_810		(0u << 26)
#define HASWELL_DDI_SPLL_FREQ_1350		(1u << 26)
#define HASWELL_DDI_SPLL_FREQ_2700		(2u << 26)
#define HASWELL_DDI_WRPLL_REF_MASK		(3u << 28)
#define HASWELL_DDI_WRPLL_REF_SSC		(1u << 28)
#define HASWELL_DDI_WRPLL_REF_NON_SSC		(2u << 28)
#define HASWELL_DDI_WRPLL_REF_LCPLL		(3u << 28)
#define HASWELL_DDI_WRPLL_REF_DIV_MASK		0xffu
#define HASWELL_DDI_WRPLL_POST_MASK		(0x3fu << 8)
#define HASWELL_DDI_WRPLL_POST_SHIFT		8
#define HASWELL_DDI_WRPLL_FB_MASK		(0xffu << 16)
#define HASWELL_DDI_WRPLL_FB_SHIFT		16

// Return the DP link symbol clock in kHz from the live Haswell DDI clock
// selection and PLL register values. A zero result means the register state
// is disabled, malformed, or not a recognized Haswell clock configuration.
inline bool
haswell_ddi_link_clock_khz(uint32 portClockSelection, uint32 lcpllControl,
	uint32 spllControl, uint32 wrpll1Control, uint32 wrpll2Control,
	uint32* _linkClockKHz)
{
	if (_linkClockKHz == NULL)
		return false;
	*_linkClockKHz = 0;

	uint32 linkClockKHz = 0;
	switch (portClockSelection & HASWELL_DDI_PORT_CLK_SEL_MASK) {
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_2700:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 540000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_1350:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 270000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_LCPLL_810:
			if ((lcpllControl & HASWELL_DDI_LCPLL_LOCK) == 0)
				return false;
			linkClockKHz = 162000;
			break;
		case HASWELL_DDI_PORT_CLK_SEL_SPLL:
			if ((spllControl & HASWELL_DDI_PLL_ENABLE) == 0)
				return false;
			switch (spllControl & HASWELL_DDI_SPLL_FREQ_MASK) {
				case HASWELL_DDI_SPLL_FREQ_810:
					linkClockKHz = 162000;
					break;
				case HASWELL_DDI_SPLL_FREQ_1350:
					linkClockKHz = 270000;
					break;
				case HASWELL_DDI_SPLL_FREQ_2700:
					linkClockKHz = 540000;
					break;
				default:
					return false;
			}
			break;
		case HASWELL_DDI_PORT_CLK_SEL_WRPLL1:
		case HASWELL_DDI_PORT_CLK_SEL_WRPLL2: {
			uint32 wrpllControl = (portClockSelection
				& HASWELL_DDI_PORT_CLK_SEL_MASK)
				== HASWELL_DDI_PORT_CLK_SEL_WRPLL1
				? wrpll1Control : wrpll2Control;
			if ((wrpllControl & HASWELL_DDI_PLL_ENABLE) == 0)
				return false;

			uint32 reference = wrpllControl & HASWELL_DDI_WRPLL_REF_MASK;
			uint32 referenceClockMHz;
			if (reference == HASWELL_DDI_WRPLL_REF_SSC
				|| reference == HASWELL_DDI_WRPLL_REF_NON_SSC) {
				referenceClockMHz = 135;
			} else if (reference == HASWELL_DDI_WRPLL_REF_LCPLL) {
				referenceClockMHz = 2700;
			} else {
				return false;
			}

			uint32 r = wrpllControl & HASWELL_DDI_WRPLL_REF_DIV_MASK;
			uint32 p = (wrpllControl & HASWELL_DDI_WRPLL_POST_MASK)
				>> HASWELL_DDI_WRPLL_POST_SHIFT;
			uint32 n = (wrpllControl & HASWELL_DDI_WRPLL_FB_MASK)
				>> HASWELL_DDI_WRPLL_FB_SHIFT;
			if (r == 0 || p == 0 || n == 0)
				return false;

			// i915's HSW decoder computes the WRPLL output as
			// refclk(MHz) * N * 100 / (P * R), then doubles it
			// to obtain the DDI link clock.
			uint64 numerator = (uint64)referenceClockMHz * n * 200;
			uint64 denominator = (uint64)p * r;
			uint64 result = numerator / denominator;
			if (result == 0 || result > 540000)
				return false;
			linkClockKHz = (uint32)result;
			break;
		}
		default:
			return false;
	}

	*_linkClockKHz = linkClockKHz;
	return true;
}


#endif // HASWELL_DDI_VALIDATION_H
