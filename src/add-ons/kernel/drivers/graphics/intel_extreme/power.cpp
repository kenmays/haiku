/*
 * Copyright 2012-2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *	Alexander von Gluck IV, kallisti5@unixzen.com
 */


#include "power.h"

#include <OS.h>


#undef TRACE
#define TRACE_POWER
#ifdef TRACE_POWER
#	define TRACE(x...) dprintf("intel_extreme:" x)
#else
#	define TRACE(x...)
#endif

#define ERROR(x...) dprintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


/*
 * Enable the ValleyView DPIO CRI clock source. This is only the clock-source
 * part of i915's DPIO common-power-well bring-up: the PUNIT power-well
 * handshake and DPIO common-reset sequencing are intentionally not performed
 * here. Callers must not treat this helper alone as proof that DPIO is ready.
 */
status_t
intel_vlv_enable_dpio_cri_clock(intel_info& info)
{
	if (!info.device_type.InGroup(INTEL_GROUP_VLV))
		return B_NOT_SUPPORTED;

	info.vlv_dpio_cri_clock_enabled = false;
	const uint32 value = read32(info, VLV_DPLL_B);
	const uint32 enabled = value | VLV_DPLL_VGA_MODE_DISABLE
		| VLV_DPLL_REF_CLK_ENABLE | VLV_DPLL_INTEGRATED_CRI_CLK;
	if (enabled != value)
		write32(info, VLV_DPLL_B, enabled);

	// i915 waits 1 us before proceeding with the DPIO common power well.
	// Keep the delay here, but do not deassert DPIO common reset or access
	// DPIO registers until the missing PUNIT power-well path is implemented.
	snooze(1);

	const uint32 readback = read32(info, VLV_DPLL_B);
	if ((readback & (VLV_DPLL_VGA_MODE_DISABLE
			| VLV_DPLL_REF_CLK_ENABLE
			| VLV_DPLL_INTEGRATED_CRI_CLK))
		!= (VLV_DPLL_VGA_MODE_DISABLE | VLV_DPLL_REF_CLK_ENABLE
			| VLV_DPLL_INTEGRATED_CRI_CLK)) {
		ERROR("ValleyView DPIO CRI clock source did not latch\n");
		return B_ERROR;
	}

	info.vlv_dpio_cri_clock_enabled = true;
	return B_OK;
}


status_t
intel_en_gating(intel_info &info)
{
	CALLED();
	// Fix some problems on certain chips (taken from X driver)
	// TODO: clean this up
	if (info.pci->device_id == 0x2a02 || info.pci->device_id == 0x2a12) {
		TRACE("i965GM/i965GME quirk\n");
		write32(info, 0x6204, (1L << 29));
	} else if (info.device_type.InGroup(INTEL_GROUP_SNB)) {
		TRACE("SandyBridge clock gating\n");
		write32(info, 0x42020, (1L << 28) | (1L << 7) | (1L << 5));
	} else if (info.device_type.InGroup(INTEL_GROUP_IVB)) {
		TRACE("IvyBridge clock gating\n");
		write32(info, 0x42020, (1L << 28));
	} else if (info.device_type.InGroup(INTEL_GROUP_VLV)) {
		TRACE("ValleyView clock gating\n");
		write32(info, VLV_DISPLAY_BASE + 0x6200, (1L << 28));
	} else if (info.device_type.InGroup(INTEL_GROUP_ILK)) {
		TRACE("IronLake clock gating\n");
		write32(info, 0x42020, (1L << 7) | (1L << 5));
	} else if (info.device_type.InGroup(INTEL_GROUP_G4x)) {
		TRACE("G4x clock gating\n");
		write32(info, 0x6204, 0);
		write32(info, 0x6208, (1L << 9) | (1L << 7) | (1L << 6));
		write32(info, 0x6210, 0);

		uint32 gateValue = (1L << 28) | (1L << 3) | (1L << 2);
		if ((info.device_type.type & INTEL_TYPE_MOBILE) == INTEL_TYPE_MOBILE) {
			TRACE("G4x mobile clock gating\n");
			gateValue |= 1L << 18;
		}
		write32(info, 0x6200, gateValue);
	} else if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		// Do not apply the legacy i965 fallback to Haswell. Its display and
		// GT clock-gating policy needs a separate Gen7.5 PRM-reviewed path;
		// preserving firmware state is safer than writing unverified bits.
		TRACE("Haswell clock-gating policy not implemented; preserving firmware state\n");
		return B_NOT_ALLOWED;
	} else {
		TRACE("i965 quirk\n");
		write32(info, 0x6204, (1L << 29) | (1L << 23));
	}
	write32(info, 0x7408, 0x10);

	return B_OK;
}


status_t
intel_en_downclock(intel_info &info)
{
	CALLED();

	if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		TRACE("%s: Haswell RC6/RPS programming is not implemented; "
			"leaving firmware policy unchanged.\n", __func__);
		return B_NOT_ALLOWED;
	}

	if (!info.device_type.InGroup(INTEL_GROUP_SNB)
		&& !info.device_type.InGroup(INTEL_GROUP_IVB)) {
		TRACE("%s: Downclocking not supported on this chipset.\n", __func__);
		return B_NOT_ALLOWED;
	}

	if((info.device_type.type & INTEL_TYPE_MOBILE) == 0) {
		// I don't see a point enabling auto-downclocking on non-mobile devices.
		TRACE("%s: Skip GPU downclocking on non-mobile device.\n", __func__);
		return B_NOT_ALLOWED;
	}
	// This implementation is limited to the verified Sandy/Ivy Bridge
	// path. Haswell exits above until its Gen7.5 PCODE/RPS sequence, mailbox
	// completion, and RC6 prerequisites are independently validated.
	int depth = 1;

	// Lets always print this for now incase it causes regressions for someone.
	ERROR("%s: Enabling Intel GPU auto downclocking depth %d\n", __func__,
		depth);

	/* Magical sequence of register writes to enable
	 * downclocking from the fine folks at Xorg
	 */
	write32(info, INTEL6_RC_STATE, 0);

	uint32 rpStateCapacity = read32(info, INTEL6_RP_STATE_CAP);
	uint32 gtPerfStatus = read32(info, INTEL6_GT_PERF_STATUS);
	uint8 maxDelay = rpStateCapacity & 0xff;
	uint8 minDelay = (rpStateCapacity & 0xff0000) >> 16;

	write32(info, INTEL6_RC_CONTROL, 0);

	write32(info, INTEL6_RC1_WAKE_RATE_LIMIT, 1000 << 16);
	write32(info, INTEL6_RC6_WAKE_RATE_LIMIT, 40 << 16 | 30);
	write32(info, INTEL6_RC6pp_WAKE_RATE_LIMIT, 30);
	write32(info, INTEL6_RC_EVALUATION_INTERVAL, 125000);
	write32(info, INTEL6_RC_IDLE_HYSTERSIS, 25);

	// TODO: Idle each ring

	write32(info, INTEL6_RC_SLEEP, 0);
	write32(info, INTEL6_RC1e_THRESHOLD, 1000);
	write32(info, INTEL6_RC6_THRESHOLD, 50000);
	write32(info, INTEL6_RC6p_THRESHOLD, 100000);
	write32(info, INTEL6_RC6pp_THRESHOLD, 64000);

	uint32 rc6Mask = INTEL6_RC_CTL_RC6_ENABLE;

	if (depth > 1)
		rc6Mask |= INTEL6_RC_CTL_RC6p_ENABLE;
	if (depth > 2)
		rc6Mask |= INTEL6_RC_CTL_RC6pp_ENABLE;

	write32(info, INTEL6_RC_CONTROL, rc6Mask | INTEL6_RC_CTL_EI_MODE(1)
		| INTEL6_RC_CTL_HW_ENABLE);
	write32(info, INTEL6_RPNSWREQ, INTEL6_FREQUENCY(10) | INTEL6_OFFSET(0)
		| INTEL6_AGGRESSIVE_TURBO);
	write32(info, INTEL6_RC_VIDEO_FREQ, INTEL6_FREQUENCY(12));

	write32(info, INTEL6_RP_DOWN_TIMEOUT, 1000000);
	write32(info, INTEL6_RP_INTERRUPT_LIMITS, maxDelay << 24 | minDelay << 16);

	write32(info, INTEL6_RP_UP_THRESHOLD, 59400);
	write32(info, INTEL6_RP_DOWN_THRESHOLD, 245000);
	write32(info, INTEL6_RP_UP_EI, 66000);
	write32(info, INTEL6_RP_DOWN_EI, 350000);

	write32(info, INTEL6_RP_IDLE_HYSTERSIS, 10);
	write32(info, INTEL6_RP_CONTROL, INTEL6_RP_MEDIA_TURBO
		| INTEL6_RP_MEDIA_HW_NORMAL_MODE | INTEL6_RP_MEDIA_IS_GFX
		| INTEL6_RP_ENABLE | INTEL6_RP_UP_BUSY_AVG
		| INTEL6_RP_DOWN_IDLE_CONT);
		// TODO: | (HASWELL ? GEN7_RP_DOWN_IDLE_AVG : INTEL6_RP_DOWN_IDLE_CONT));

	// TODO: wait for (read32(INTEL6_PCODE_MAILBOX) & INTEL6_PCODE_READY)
	write32(info, INTEL6_PCODE_DATA, 0);
	write32(info, INTEL6_PCODE_MAILBOX, INTEL6_PCODE_READY
		| INTEL6_PCODE_WRITE_MIN_FREQ_TABLE);
	// TODO: wait for (read32(INTEL6_PCODE_MAILBOX) & INTEL6_PCODE_READY)

	// TODO: check for overclock support and set.

	// Calculate limits and enforce them
	uint8 gtPerfShift = (gtPerfStatus & 0xff00) >> 8;
	if (gtPerfShift >= maxDelay)
		gtPerfShift = maxDelay;
	uint32 limits = maxDelay << 24;
	if (gtPerfShift <= minDelay) {
		gtPerfShift = minDelay;
		limits |= minDelay << 16;
	}
	write32(info, INTEL6_RP_INTERRUPT_LIMITS, limits);

	write32(info, INTEL6_RPNSWREQ, INTEL6_FREQUENCY(gtPerfShift)
		| INTEL6_OFFSET(0) | INTEL6_AGGRESSIVE_TURBO);

	// Requires MSI to be enabled.
	write32(info, INTEL6_PMIER, INTEL6_PM_DEFERRED_EVENTS);
	// TODO: Review need for spin lock irq rps here?
	write32(info, INTEL6_PMIMR, 0);
	// TODO: Review need for spin unlock irq rps here?
	write32(info, INTEL6_PMINTRMSK, 0);

	return B_OK;
}
