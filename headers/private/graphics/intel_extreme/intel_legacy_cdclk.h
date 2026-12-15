/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Read-only legacy Intel display core clock strap decoders.
 */
#ifndef INTEL_LEGACY_CDCLK_H
#define INTEL_LEGACY_CDCLK_H

#include <SupportDefs.h>



enum intel_legacy_hpll_platform {
	INTEL_LEGACY_HPLL_I965GM,
	INTEL_LEGACY_HPLL_G33,
	INTEL_LEGACY_HPLL_GM45,
	INTEL_LEGACY_HPLL_G45
};


static inline bool
intel_legacy_hpll_vco(uint8 selector, intel_legacy_hpll_platform platform,
	uint32* _vcoKHz)
{
	if (_vcoKHz == NULL || selector >= 8)
		return false;

	static const uint32 i965gmVco[] = {
		3200000, 4000000, 5333333, 6400000,
		3333333, 3566667, 4266667, 0
	};
	static const uint32 g33Vco[] = {
		3200000, 4000000, 5333333, 4800000,
		6400000, 0, 0, 0
	};
	static const uint32 gm45Vco[] = {
		3200000, 4000000, 5333333, 6400000,
		2666667, 4266667, 0, 0
	};
	static const uint32 g45Vco[] = {
		3200000, 4000000, 5333333, 4800000,
		0, 0, 0, 0
	};

	const uint32* table = NULL;
	switch (platform) {
		case INTEL_LEGACY_HPLL_I965GM:
			table = i965gmVco;
			break;
		case INTEL_LEGACY_HPLL_G33:
			table = g33Vco;
			break;
		case INTEL_LEGACY_HPLL_GM45:
			table = gm45Vco;
			break;
		case INTEL_LEGACY_HPLL_G45:
			table = g45Vco;
			break;
		default:
			return false;
	}

	if (table[selector] == 0)
		return false;

	*_vcoKHz = table[selector];
	return true;
}


static inline bool
intel_i85x_cdclk(uint16 hpllcc, uint8 revision, uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	// 852GM/852GMV revision 1 parts support only the 133 MHz clock and
	// do not require a valid HPLLCC read.
	if (revision == 1) {
		*_clockKHz = 133333;
		return true;
	}
	if (hpllcc == 0xffff)
		return false;

	uint32 clockKHz;
	switch (hpllcc & 0x7) {
		case 0: // 133/200
		case 1: // 100/200
		case 4: // 133/200 alternate
			clockKHz = 200000;
			break;
		case 2: // 100/133
			clockKHz = 133333;
			break;
		case 3: // 133/266
		case 5: // 133/266 alternate
		case 6: // 166/266
			clockKHz = 266667;
			break;
		case 7: // 166/250
			clockKHz = 250000;
			break;
		default:
			return false;
	}

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_i915gm_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	if ((gcfgc & (1 << 7)) != 0)
		clockKHz = 133333;
	else if ((gcfgc & (7 << 4)) == (4 << 4))
		clockKHz = 333333;
	else
		clockKHz = 190000;

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_i945gm_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	if ((gcfgc & (1 << 7)) != 0)
		clockKHz = 133333;
	else if ((gcfgc & (7 << 4)) == (4 << 4))
		clockKHz = 320000;
	else
		clockKHz = 200000;

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_pineview_cdclk(uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	switch (gcfgc & (7 << 4)) {
		case (0 << 4):
			clockKHz = 266667;
			break;
		case (1 << 4):
			clockKHz = 333333;
			break;
		case (2 << 4):
			clockKHz = 444444;
			break;
		case (5 << 4):
			clockKHz = 200000;
			break;
		case (6 << 4):
			clockKHz = 133333;
			break;
		case (7 << 4):
			clockKHz = 166667;
			break;
		default:
			return false;
	}

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_i845_cdclk(uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	*_clockKHz = 200000;
	return true;
}


static inline bool
intel_i965g_cdclk(uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	*_clockKHz = 400000;
	return true;
}


static inline bool
intel_i865_cdclk(uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	*_clockKHz = 266667;
	return true;
}


static inline bool
intel_i830_cdclk(uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	*_clockKHz = 133333;
	return true;
}


static inline bool
intel_i965gm_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	static const uint8 div3200[] = {16, 10, 8};
	static const uint8 div4000[] = {20, 12, 10};
	static const uint8 div5333[] = {24, 16, 14};
	const uint8* dividers = NULL;

	switch (hpllVcoKHz) {
		case 3200000:
			dividers = div3200;
			break;
		case 4000000:
			dividers = div4000;
			break;
		case 5333333:
			dividers = div5333;
			break;
		default:
			return false;
	}

	uint32 selector = ((gcfgc >> 8) & 0x1f);
	if (selector == 0 || selector > 3)
		return false;

	uint32 divider = dividers[selector - 1];
	*_clockKHz = (hpllVcoKHz + divider / 2) / divider;
	return true;
}


static inline bool
intel_g33_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	static const uint8 div3200[] = {12, 10, 8, 7, 5, 16};
	static const uint8 div4000[] = {14, 12, 10, 8, 6, 20};
	static const uint8 div4800[] = {20, 14, 12, 10, 8, 24};
	static const uint8 div5333[] = {20, 16, 12, 12, 8, 28};
	const uint8* dividers = NULL;

	switch (hpllVcoKHz) {
		case 3200000:
			dividers = div3200;
			break;
		case 4000000:
			dividers = div4000;
			break;
		case 4800000:
			dividers = div4800;
			break;
		case 5333333:
			dividers = div5333;
			break;
		default:
			return false;
	}

	uint32 selector = (gcfgc >> 4) & 0x7;
	if (selector >= 6)
		return false;

	uint32 divider = dividers[selector];
	*_clockKHz = (hpllVcoKHz + divider / 2) / divider;
	return true;
}


static inline bool
intel_gm45_cdclk(uint32 hpllVcoKHz, uint16 gcfgc, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 clockKHz;
	switch (hpllVcoKHz) {
		case 2666667:
		case 4000000:
		case 5333333:
			clockKHz = (gcfgc & (1 << 12)) != 0 ? 333333 : 222222;
			break;
		case 3200000:
			clockKHz = (gcfgc & (1 << 12)) != 0 ? 320000 : 228571;
			break;
		default:
			return false;
	}

	*_clockKHz = clockKHz;
	return true;
}


/*
 * Broxton/Apollo Lake display-core clock readout. The DE PLL has a fixed
 * 19.2 MHz reference. When it is disabled, CDCLK bypasses the PLL at
 * 19.2 MHz. When enabled, require the lock bit and decode the CD2X divider.
 * Return kHz; reserved divider encodings fail closed.
 */
static inline bool
intel_bxt_cdclk(uint32 pllEnable, uint32 pllControl, uint32 cdclkControl,
	uint32* _clockKHz)
{
	if (_clockKHz == NULL)
		return false;

	const uint32 kReferenceKHz = 19200;
	const uint32 kPllEnable = 1UL << 31;
	const uint32 kPllLock = 1UL << 30;
	const uint32 kRatioMask = 0xff;
	const uint32 kDividerMask = 3UL << 22;

	if ((pllEnable & kPllEnable) == 0) {
		*_clockKHz = kReferenceKHz;
		return true;
	}
	if ((pllEnable & kPllLock) == 0)
		return false;

	uint32 ratio = pllControl & kRatioMask;
	if (ratio == 0)
		return false;

	uint32 divider;
	switch (cdclkControl & kDividerMask) {
		case 0: divider = 2; break;
		case 1UL << 22: divider = 3; break;
		case 2UL << 22: divider = 4; break;
		case 3UL << 22: divider = 8; break;
		default: return false;
	}

	uint32 vcoKHz = ratio * kReferenceKHz;
	*_clockKHz = (vcoKHz + divider / 2) / divider;
	return true;
}


/*
 * Read-only Haswell/Broadwell CDCLK strap decoder.
 *
 * i915 selects FCLK first, then applies the CDCLK fuse limit, then decodes
 * LCPLL frequency. Haswell ULX is identified by its two documented PCI
 * device IDs; ULT devices use the 450 MHz setting. Broadwell has its own
 * LCPLL frequency selector table.
 */
static inline bool
intel_is_haswell_ulx_device(uint16 deviceID)
{
	return deviceID == 0x0a0e || deviceID == 0x0a1e;
}


static inline bool
intel_hsw_bdw_cdclk(uint32 lcpll, uint32 fuseStrap, bool broadwell,
	bool haswellULT, bool haswellULX,
	uint32* _clockKHz)
{
	if (_clockKHz == NULL || lcpll == 0xffffffff)
		return false;

	uint32 clockKHz;
	if ((lcpll & (1UL << 21)) != 0) {
		clockKHz = 800000;
	} else {
		if (fuseStrap == 0xffffffff)
			return false;
		if ((fuseStrap & (1UL << 24)) != 0) {
			clockKHz = 450000;
		} else {
			uint32 selector = lcpll & (3UL << 26);
			if (selector == (0UL << 26)) {
				clockKHz = 450000;
			} else if (broadwell) {
				switch (selector) {
					case (1UL << 26): clockKHz = 540000; break;
					case (2UL << 26): clockKHz = 337500; break;
					case (3UL << 26): clockKHz = 675000; break;
					default: return false;
				}
			} else {
				clockKHz = haswellULX ? 337500 : haswellULT ? 450000 : 540000;
			}
		}
	}

	*_clockKHz = clockKHz;
	return true;
}


static inline bool
intel_legacy_mchbar_enabled(uint32 mchbarConfig, uint32 enableMask = 1)
{
	return mchbarConfig != 0xffffffff && enableMask != 0
		&& (mchbarConfig & enableMask) != 0;
}


/*
 * Decode the Gen3+ HRAWCLK strap. The register reports the FSB strap;
 * HRAWCLK is one quarter of that frequency. Return Hz and reject reserved
 * selectors rather than silently substituting a default clock.
 */
static inline bool
intel_i9xx_hrawclk(uint32 clkcfg, bool mobile, uint32* _clockHz)
{
	if (_clockHz == NULL || clkcfg == 0xffffffff)
		return false;

	uint32 selector = clkcfg & 0x7;
	uint32 clockHz;
	if (mobile) {
		switch (selector) {
			case 0: clockHz = 100000000; break;
			case 1: clockHz = 133333000; break;
			case 3: clockHz = 166667000; break;
			case 2: clockHz = 200000000; break;
			case 6: clockHz = 266667000; break;
			case 7: clockHz = 333333000; break;
			default: return false;
		}
	} else {
		switch (selector) {
			case 5: clockHz = 100000000; break;
			case 1: clockHz = 133333000; break;
			case 3: clockHz = 166667000; break;
			case 2: clockHz = 200000000; break;
			case 0: clockHz = 266667000; break;
			case 4: clockHz = 333333000; break;
			case 6: clockHz = 400000000; break;
			default: return false;
		}
	}

	*_clockHz = clockHz;
	return true;
}


static inline bool
intel_legacy_cdclk(uint8 hpllSelector, uint16 gcfgc,
	intel_legacy_hpll_platform platform, uint32* _clockKHz)
{
	if (_clockKHz == NULL || gcfgc == 0xffff)
		return false;

	uint32 vcoKHz = 0;
	if (!intel_legacy_hpll_vco(hpllSelector, platform, &vcoKHz))
		return false;

	switch (platform) {
		case INTEL_LEGACY_HPLL_I965GM:
			return intel_i965gm_cdclk(vcoKHz, gcfgc, _clockKHz);
		case INTEL_LEGACY_HPLL_G33:
		case INTEL_LEGACY_HPLL_G45:
			return intel_g33_cdclk(vcoKHz, gcfgc, _clockKHz);
		case INTEL_LEGACY_HPLL_GM45:
			return intel_gm45_cdclk(vcoKHz, gcfgc, _clockKHz);
		default:
			return false;
	}
}


#endif /* INTEL_LEGACY_CDCLK_H */
