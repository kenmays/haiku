/*
 * Copyright 2011-2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz, mmlr@mlotz.ch
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 */
#include "Pipes.h"

#include "accelerant.h"
#include "accelerant_protos.h"
#include "intel_extreme.h"
#include "intel_gen12_scanout_validation.h"

#include <stdlib.h>
#include <string.h>

#include <OS.h>

#include <new>


#undef TRACE
#define TRACE_PIPE
#ifdef TRACE_PIPE
#	define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#	define TRACE(x...) ;
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


// PIPE: 6
// PLANE: 7


status_t
initialize_tgl_display_core_early()
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL))
		return B_OK;

	// Intel Tiger Lake PRM Vol. 12 requires the south-display reset
	// handshake and RAWCLK_FREQ programming before GMBUS, hotplug, or
	// panel-power sequencing. This is called before probe_ports().
	uint32 resetOptions = read32(INTEL_TGL_NDE_RSTWRN_OPT);
	write32(INTEL_TGL_NDE_RSTWRN_OPT,
		resetOptions | INTEL_TGL_PCH_RESET_HANDSHAKE);
	if ((read32(INTEL_TGL_NDE_RSTWRN_OPT)
			& INTEL_TGL_PCH_RESET_HANDSHAKE) == 0) {
		return B_NOT_SUPPORTED;
	}

	uint32 pchFuses = read32(INTEL_TGL_PCH_DISPLAY_FUSES);
	uint32 rawClockValue = intel_tgl_raw_clock_value(pchFuses);
	const uint32 rawClockMask = INTEL_TGL_RAWCLK_INTEGER_MASK
		| INTEL_TGL_RAWCLK_FRACTION_NUM_MASK
		| INTEL_TGL_RAWCLK_FRACTION_DEN_MASK
		| INTEL_TGL_RAWCLK_MHZ_MASK;
	uint32 rawClock = read32(INTEL_TGL_RAWCLK_FREQ);
	rawClock = (rawClock & ~rawClockMask) | rawClockValue;
	write32(INTEL_TGL_RAWCLK_FREQ, rawClock);
	if ((read32(INTEL_TGL_RAWCLK_FREQ) & rawClockMask) != rawClockValue)
		return B_NOT_SUPPORTED;

	// Initialize Combo PHY A before B/C: Intel's PRM identifies A as
	// the compensation source for B, C, and display DLLs. The register
	// offsets below are the Tiger Lake Vol. 2c Part 1/2 definitions.
	const uint32 compDw0[] = {INTEL_TGL_PORT_COMP_DW0_A,
		INTEL_TGL_PORT_COMP_DW0_B, INTEL_TGL_PORT_COMP_DW0_C};
	const uint32 phyMisc[] = {INTEL_TGL_PHY_MISC_A,
		INTEL_TGL_PHY_MISC_B, INTEL_TGL_PHY_MISC_C};
	const uint32 clDw5[] = {INTEL_TGL_PORT_CL_DW5_A,
		INTEL_TGL_PORT_CL_DW5_B, INTEL_TGL_PORT_CL_DW5_C};
	const uint32 compDw1[] = {INTEL_TGL_PORT_COMP_DW1_A,
		INTEL_TGL_PORT_COMP_DW1_B, INTEL_TGL_PORT_COMP_DW1_C};
	const uint32 compDw3[] = {INTEL_TGL_PORT_COMP_DW3_A,
		INTEL_TGL_PORT_COMP_DW3_B, INTEL_TGL_PORT_COMP_DW3_C};
	const uint32 compDw8[] = {INTEL_TGL_PORT_COMP_DW8_A,
		INTEL_TGL_PORT_COMP_DW8_B, INTEL_TGL_PORT_COMP_DW8_C};
	const uint32 compDw9[] = {INTEL_TGL_PORT_COMP_DW9_A,
		INTEL_TGL_PORT_COMP_DW9_B, INTEL_TGL_PORT_COMP_DW9_C};
	const uint32 compDw10[] = {INTEL_TGL_PORT_COMP_DW10_A,
		INTEL_TGL_PORT_COMP_DW10_B, INTEL_TGL_PORT_COMP_DW10_C};
	const uint32 txDw8Lane0[] = {INTEL_TGL_PORT_TX_DW8_LN0_A,
		INTEL_TGL_PORT_TX_DW8_LN0_B, INTEL_TGL_PORT_TX_DW8_LN0_C};
	const uint32 txDw8Group[] = {INTEL_TGL_PORT_TX_DW8_GRP_A,
		INTEL_TGL_PORT_TX_DW8_GRP_B, INTEL_TGL_PORT_TX_DW8_GRP_C};
	const uint32 pcsDw1Lane0[] = {INTEL_TGL_PORT_PCS_DW1_LN0_A,
		INTEL_TGL_PORT_PCS_DW1_LN0_B, INTEL_TGL_PORT_PCS_DW1_LN0_C};
	const uint32 pcsDw1Group[] = {INTEL_TGL_PORT_PCS_DW1_GRP_A,
		INTEL_TGL_PORT_PCS_DW1_GRP_B, INTEL_TGL_PORT_PCS_DW1_GRP_C};

	// A sink must never be left in service without its source.
	// If firmware initialized B/C but not A, do not attempt to repair the
	// dependency live; fail closed rather than disturb an active PHY.
	const bool sourceInitialized
		= (read32(compDw0[0]) & INTEL_TGL_PORT_COMP_INITIALIZED) != 0;
	if (!sourceInitialized
		&& (((read32(compDw0[1]) | read32(compDw0[2]))
			& INTEL_TGL_PORT_COMP_INITIALIZED) != 0)) {
		return B_NOT_SUPPORTED;
	}

	for (uint32 phy = 0; phy < 3; phy++) {
		// Intel specifies that an initialized PHY may be left untouched.
		if ((read32(compDw0[phy]) & INTEL_TGL_PORT_COMP_INITIALIZED) != 0)
			continue;

		intel_tgl_procmon_values references;
		if (!intel_tgl_get_procmon_values(read32(compDw3[phy]), references))
			return B_NOT_SUPPORTED;

		// DCC susclk: odcc_clk_sel=1, divider select=00. Read lane 0,
		// then write the group address as required for common lane values.
		uint32 value = read32(txDw8Lane0[phy]);
		value &= ~INTEL_TGL_PORT_TX_ODCC_DIV_MASK;
		value |= INTEL_TGL_PORT_TX_ODCC_CLK_SEL;
		write32(txDw8Group[phy], value);

		// Intel PRM Vol. 12 specifies DCC continuous mode.
		value = read32(pcsDw1Lane0[phy]);
		value &= ~INTEL_TGL_PORT_PCS_DCC_MODE_MASK;
		value |= INTEL_TGL_PORT_PCS_DCC_CONTINUOUS;
		write32(pcsDw1Group[phy], value);

		// Release the PHY compensation power-down request, preserving
		// unrelated and reserved fields.
		value = read32(phyMisc[phy]);
		write32(phyMisc[phy],
			value & ~INTEL_TGL_PHY_MISC_COMP_PWR_DOWN);

		// Preserve all non-reference fields in DW1; DW9/DW10 are fully
		// defined by the PRM table for the detected process/voltage bin.
		value = read32(compDw1[phy]);
		value = (value & ~INTEL_TGL_PORT_COMP_REF_MASK)
			| references.dw1;
		write32(compDw1[phy], value);
		write32(compDw9[phy], references.dw9);
		write32(compDw10[phy], references.dw10);

		// PHY A is the compensation source. B and C consume its reference.
		if (phy == 0) {
			value = read32(compDw8[phy]);
			write32(compDw8[phy],
				value | INTEL_TGL_PORT_COMP_IREFGEN);
		}

		// Mark initialized only after all prerequisites have been set.
		value = read32(compDw0[phy]);
		write32(compDw0[phy],
			value | INTEL_TGL_PORT_COMP_INITIALIZED);

		value = read32(clDw5[phy]);
		write32(clDw5[phy],
			value | INTEL_TGL_PORT_CL_POWER_DOWN_ENABLE);

		if ((read32(compDw0[phy]) & INTEL_TGL_PORT_COMP_INITIALIZED) == 0
			|| (read32(clDw5[phy])
				& INTEL_TGL_PORT_CL_POWER_DOWN_ENABLE) == 0) {
			return B_NOT_SUPPORTED;
		}
	}

	return B_OK;
}


static bool
wait_for_tgl_status(uint32 registerAddress, uint32 mask, uint32 timeoutUs)
{
	for (uint32 i = 0; i < timeoutUs; i++) {
		if ((read32(registerAddress) & mask) == mask)
			return true;
		spin(1);
	}
	return false;
}


static bool
wait_for_adlp_pcode_mailbox_idle(uint32 timeoutUs)
{
	uint32 elapsed = 0;
	while (elapsed < timeoutUs && elapsed < 500) {
		if ((read32(INTEL_TGL_GT_MAILBOX_INTERFACE)
				& INTEL_TGL_GT_MAILBOX_BUSY) == 0) {
			return true;
		}
		spin(1);
		elapsed++;
	}

	while (elapsed < timeoutUs) {
		if ((read32(INTEL_TGL_GT_MAILBOX_INTERFACE)
				& INTEL_TGL_GT_MAILBOX_BUSY) == 0) {
			return true;
		}
		uint32 delay = timeoutUs - elapsed < 100
			? timeoutUs - elapsed : 100;
		snooze(delay);
		elapsed += delay;
	}
	return (read32(INTEL_TGL_GT_MAILBOX_INTERFACE)
		& INTEL_TGL_GT_MAILBOX_BUSY) == 0;
}


// Read both PCODE memory-latency response words for Alder Lake-P.
// The shared accelerant lock serializes this reader with this accelerant's
// display-voltage mailbox requests. Busy checks detect an already-active
// transaction but are not a global lock against unrelated GT clients; do not
// enable scanout until that assumption is validated for this platform/stack.
status_t
intel_adlp_read_wm_latencies(uint32* latencies)
{
	if (gInfo == NULL || gInfo->shared_info == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_ALD)) {
		return B_NOT_SUPPORTED;
	}
	if (latencies == NULL)
		return B_BAD_VALUE;

	Autolock mailboxLocker(gInfo->shared_info->accelerant_lock);

	uint32 response[2] = {};
	for (uint32 selector = 0; selector < 2; selector++) {
		// Linux i915 allows 500us fast polling followed by a 20ms
		// completion timeout. This bounded accelerant wait is deliberately
		// conservative and fails closed if PCODE does not respond.
		if (!wait_for_adlp_pcode_mailbox_idle(20500))
			return B_TIMED_OUT;

		write32(INTEL_TGL_GT_MAILBOX_DATA_LOW, selector);
		write32(INTEL_TGL_GT_MAILBOX_DATA_HIGH, 0);
		write32(INTEL_TGL_GT_MAILBOX_INTERFACE,
			INTEL_TGL_GT_MAILBOX_READ_MEM_LATENCY);

		if (!wait_for_adlp_pcode_mailbox_idle(20500))
			return B_TIMED_OUT;

		uint32 mailboxStatus = read32(INTEL_TGL_GT_MAILBOX_INTERFACE);
		if ((mailboxStatus & 0xff) != 0)
			return B_ERROR;

		response[selector] = read32(INTEL_TGL_GT_MAILBOX_DATA_LOW);
	}

	return intel_adlp_decode_wm_latencies(response[0], response[1],
		6, 3, false, latencies) ? B_OK : B_BAD_VALUE;
}


// The GT mailbox is shared with other GT power-controller clients. Never
// overwrite a command while the interface busy bit is set.
static bool
wait_for_tgl_mailbox_idle(uint32 timeoutUs)
{
	for (uint32 elapsed = 0; elapsed < timeoutUs; elapsed++) {
		if ((read32(INTEL_TGL_GT_MAILBOX_INTERFACE)
				& INTEL_TGL_GT_MAILBOX_BUSY) == 0) {
			return true;
		}
		spin(1);
	}
	return false;
}


status_t
intel_tgl_request_display_voltage_before_frequency_change(void)
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL))
		return B_OK;

	// The DPLL/modeset caller already holds accelerant_lock. Do not
	// recursively acquire it here.

	// Intel Tiger Lake PRM Vol. 12, page 195. Request maximum voltage,
	// then retry until PCU acknowledges bit 0 in Data Low. A timeout means
	// the caller must not change any display clock.
	uint32 elapsed = 0;
	if (!wait_for_tgl_mailbox_idle(150))
		return B_TIMED_OUT;
	while (elapsed < 3000) {
		write32(INTEL_TGL_GT_MAILBOX_DATA_LOW, 3);
		write32(INTEL_TGL_GT_MAILBOX_DATA_HIGH, 0);
		write32(INTEL_TGL_GT_MAILBOX_INTERFACE,
			INTEL_TGL_GT_MAILBOX_DISPLAY_VOLTAGE);
		if (!wait_for_tgl_mailbox_idle(150))
			return B_TIMED_OUT;
		elapsed += 150;
		if ((read32(INTEL_TGL_GT_MAILBOX_DATA_LOW) & 1) != 0)
			return B_OK;

		// PCU firmware may need at least 500 us before retrying. Do not
		// exceed the PRM's 3 ms total retry window.
		uint32 retryDelay = elapsed + 500 > 3000
			? 3000 - elapsed : 500;
		spin(retryDelay);
		elapsed += retryDelay;
	}
	return B_TIMED_OUT;
}


status_t
intel_tgl_request_display_voltage_after_frequency_change(uint32 level)
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL))
		return B_OK;
	if (level > 3)
		return B_BAD_VALUE;

	// The DPLL/modeset caller already holds accelerant_lock. Do not
	// recursively acquire it here.

	// Per the PRM, the after-change request is asynchronous. Wait only for
	// a prior mailbox transaction to finish; do not wait for voltage settling.
	if (!wait_for_tgl_mailbox_idle(150))
		return B_TIMED_OUT;
	write32(INTEL_TGL_GT_MAILBOX_DATA_LOW, level);
	write32(INTEL_TGL_GT_MAILBOX_DATA_HIGH, 0);
	write32(INTEL_TGL_GT_MAILBOX_INTERFACE,
		INTEL_TGL_GT_MAILBOX_DISPLAY_VOLTAGE);
	return B_OK;
}


status_t
enable_tgl_power_wells_for_assigned_pipes()
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL))
		return B_OK;

	uint32 pipeMask = 0;
	for (uint32 i = 0; i < gInfo->port_count; i++) {
		Port* port = gInfo->ports[i];
		if (port == NULL || !port->IsConnected() || port->GetPipe() == NULL)
			continue;
		int index = (int)port->GetPipe()->Index() - (int)INTEL_PIPE_A;
		if (index >= 0 && index < 4)
			pipeMask |= 1UL << index;
	}
	if (pipeMask == 0)
		return B_NOT_SUPPORTED;

	// CDCLK is required by most display-engine functions. GT-mailbox
	// voltage requests are implemented for DDI DPLL transitions, but CDCLK
	// PLL reprogramming remains disabled until the full all-pipes-off mode-set
	// sequence and clock-dependent watermark updates are integrated.
	if (!intel_tgl_cdclk_configuration_is_valid(
			read32(ICL_DSSM), read32(INTEL_TGL_CDCLK_PLL_ENABLE),
			read32(INTEL_TGL_CDCLK_CTL))) {
		return B_NOT_SUPPORTED;
	}

	// Tiger Lake's power-well dependency chain is PG0 -> PG1 -> PG2
	// -> PG3 -> PG4 -> PG5. Pipe B requires PG3, Pipe C PG4, and Pipe D
	// PG5. Do not skip intermediate wells even when their own functions
	// (such as Pipe A VDSC) are not being used.
	uint32 lastPowerWell
		= intel_tgl_required_power_well_for_pipe_mask(pipeMask);
	if (lastPowerWell == 0)
		return B_NOT_SUPPORTED;

	if (!wait_for_tgl_status(INTEL_TGL_FUSE_STATUS,
			INTEL_TGL_PG0_DISTRIBUTION_DONE, 20)) {
		return B_NOT_SUPPORTED;
	}

	const uint32 requestBits[] = {0, INTEL_TGL_PG1_REQUEST,
		INTEL_TGL_PG2_REQUEST, INTEL_TGL_PG3_REQUEST,
		INTEL_TGL_PG4_REQUEST, INTEL_TGL_PG5_REQUEST};
	const uint32 stateBits[] = {0, INTEL_TGL_PG1_STATE,
		INTEL_TGL_PG2_STATE, INTEL_TGL_PG3_STATE,
		INTEL_TGL_PG4_STATE, INTEL_TGL_PG5_STATE};
	const uint32 fuseBits[] = {0, INTEL_TGL_PG1_DISTRIBUTION_DONE,
		INTEL_TGL_PG2_DISTRIBUTION_DONE, INTEL_TGL_PG3_DISTRIBUTION_DONE,
		INTEL_TGL_PG4_DISTRIBUTION_DONE, INTEL_TGL_PG5_DISTRIBUTION_DONE};

	for (uint32 well = 1; well <= lastPowerWell; well++) {
		uint32 control = read32(INTEL_TGL_PWR_WELL_CTL2);
		if ((control & requestBits[well]) == 0) {
			write32(INTEL_TGL_PWR_WELL_CTL2, control | requestBits[well]);
			read32(INTEL_TGL_PWR_WELL_CTL2);
		}

		// PG1 can take 45 us on a 24 MHz reference clock. The remaining
		// wells are specified to complete within 20 us.
		uint32 timeoutUs = well == 1 ? 45 : 20;
		if (!wait_for_tgl_status(INTEL_TGL_PWR_WELL_CTL2,
				stateBits[well], timeoutUs)
			|| !wait_for_tgl_status(INTEL_TGL_FUSE_STATUS,
				fuseBits[well], 20)) {
			return B_NOT_SUPPORTED;
		}
	}

	return B_OK;
}


void
disable_gen12_cursor()
{
	if (gInfo->shared_info->device_type.Generation() < 12)
		return;

	for (uint32 i = 0; i < gInfo->pipe_count; i++) {
		if (gInfo->pipes[i] == NULL || !gInfo->pipes[i]->IsEnabled())
			continue;
		const uint32 offset = i == 3 ? INTEL_PLANE_OFFSET * 3
			: i * INTEL_PLANE_OFFSET;
		// Gen12 CUR_CTL uses a mode-select field in bits 5:0. Zero disables
		// the cursor and avoids the legacy bit-31 encoding.
		write32(INTEL_CURSOR_CONTROL + offset, 0);
		read32(INTEL_CURSOR_CONTROL + offset);
	}
}


static bool
wait_for_tgl_pipe_vblank(uint32 pipeOffset)
{
	// PIPE_SCANLINE resets at the first active line. VBLANK_START/END
	// are stored as line-number-minus-one fields.
	uint32 vblank = read32(INTEL_DISPLAY_A_VBLANK + pipeOffset);
	uint32 start = vblank & 0xffff;
	uint32 end = (vblank >> 16) & 0xffff;
	if (start >= end)
		return false;

	bool leftVblank = false;
	for (uint32 i = 0; i < 50000; i++) {
		uint32 line = read32(INTEL_TGL_PIPE_SCANLINE_A + pipeOffset)
			& 0x1fff;
		if (line <= start || line > end) {
			leftVblank = true;
			break;
		}
		spin(1);
	}
	if (!leftVblank)
		return false;

	for (uint32 i = 0; i < 50000; i++) {
		uint32 line = read32(INTEL_TGL_PIPE_SCANLINE_A + pipeOffset)
			& 0x1fff;
		if (line > start && line <= end)
			return true;
		spin(1);
	}
	return false;
}


static bool
program_tgl_mbus_abox_credits()
{
	const uint32 registers[] = {
		INTEL_TGL_MBUS_ABOX_CTL,
		INTEL_TGL_MBUS_ABOX1_CTL,
		INTEL_TGL_MBUS_ABOX2_CTL
	};
	const uint32 creditValue = (1UL << 20) | (1UL << 16)
		| (16UL << 8) | 16UL;
	const uint32 preserveMask = (0x1fUL << 22) | (1UL << 13)
		| (7UL << 5);

	for (uint32 i = 0; i < 3; i++) {
		uint32 control = read32(registers[i]);
		control = (control & preserveMask) | creditValue;
		write32(registers[i], control);
		uint32 readback = read32(registers[i]);
		if ((readback & ((1UL << 31) | (3UL << 20)
				| (0x0fUL << 16) | (0x1fUL << 8) | 0x1fUL))
			!= ((1UL << 31) | creditValue)) {
			return false;
		}
	}
	return true;
}


static bool
disable_tgl_bw_buddy()
{
	// The accelerant has no reliable memory-controller topology query.
	// Intel's PRM directs software to disable BW_BUDDY for configurations
	// not present in its memory table; treat unknown topology conservatively.
	const uint32 controls[] = {
		INTEL_TGL_BW_BUDDY1_CTL, INTEL_TGL_BW_BUDDY2_CTL
	};
	const uint32 pageMasks[] = {
		INTEL_TGL_BW_BUDDY1_PAGE_MASK,
		INTEL_TGL_BW_BUDDY2_PAGE_MASK
	};
	for (uint32 i = 0; i < 2; i++) {
		uint32 control = read32(controls[i]);
		write32(controls[i], control | INTEL_TGL_BW_BUDDY_DISABLE);
		if ((read32(controls[i]) & INTEL_TGL_BW_BUDDY_DISABLE) == 0)
			return false;

		write32(pageMasks[i], 0);
		if ((read32(pageMasks[i]) & 0x0fffffff) != 0)
			return false;
	}
	return true;
}


static bool
enable_tgl_dbuf_slice(uint32 controlRegister, uint32 serviceRegister)
{
	// DBUF_CTL2 service intervals must be nonzero. Preserve firmware's
	// platform-specific service values; the PRM does not provide defaults.
	uint32 service = read32(serviceRegister);
	if (((service >> 8) & 0x1f) == 0
		|| ((service >> 4) & 0x0f) == 0
		|| (service & 0x0f) == 0) {
		return false;
	}

	uint32 control = read32(controlRegister);
	// Display version 12 has tracker-state service defaulted to 8 by
	// hardware. Do not overwrite this field; reject unexpected state.
	if (((control >> 19) & 0x1f) != 8)
		return false;
	if ((control & INTEL_DBUF_POWER_REQUEST) == 0) {
		write32(controlRegister, control | INTEL_DBUF_POWER_REQUEST);
		read32(controlRegister);
	}

	// Tiger Lake PRM requires the DBUF power state within 10 us.
	for (uint32 i = 0; i < 10; i++) {
		control = read32(controlRegister);
		if ((control & (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON))
			== (INTEL_DBUF_POWER_REQUEST | INTEL_DBUF_POWERED_ON)) {
			return true;
		}
		spin(1);
	}
	return false;
}


status_t
program_tgl_basic_display_buffers()
{
	if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_TGL))
		return B_NOT_SUPPORTED;

	// Intel Tiger Lake PRM Vol. 12, "Display Buffer Allocation and
	// Watermark Programming Prior to OS Boot": the basic configuration
	// supports four pipes, one linear RGB plane per pipe, no cursor, and
	// disables higher-level watermarks (package power-saving states).
	const uint32 pipeOffsets[] = {
		0, INTEL_PLANE_OFFSET, INTEL_PLANE_OFFSET * 2,
		INTEL_PLANE_OFFSET * 3
	};
	// Allocation updates must not race active fetches. This function is
	// called during modesetting after the primary planes have been blanked.
	bool activePipes[4] = {};
	uint32 activePipeMask = 0;
	bool foundActivePipe = false;
	for (uint32 i = 0; i < 4; i++) {
		if (gInfo->pipes[i] == NULL || !gInfo->pipes[i]->IsEnabled())
			continue;
		activePipes[i] = true;
		activePipeMask |= 1UL << i;
		foundActivePipe = true;
		const uint32 offset = pipeOffsets[i];
		if ((read32(INTEL_DISPLAY_A_CONTROL + offset)
				& DISPLAY_CONTROL_ENABLED) != 0) {
			return B_NOT_SUPPORTED;
		}
		// The pre-OS profile reserves one universal plane per pipe. Do not
		// steal DBUF allocation from an active secondary universal plane.
		for (uint32 secondary = 1; secondary <= 2; secondary++) {
			if ((read32(INTEL_DISPLAY_A_CONTROL + offset
					+ secondary * 0x100) & DISPLAY_CONTROL_ENABLED) != 0) {
				return B_NOT_SUPPORTED;
			}
		}
		// Gen12 cursor enable is CUR_CTL[5:0], not the legacy bit 31.
		// The legacy cursor hooks now request software fallback, so make
		// sure any firmware cursor is disabled before using the no-cursor
		// DBUF allocation profile.
		write32(INTEL_CURSOR_CONTROL + offset, 0);
		if ((read32(INTEL_CURSOR_CONTROL + offset)
				& (CURSOR_MODE_MASK_TGL | CURSOR_PIPE_CSC_ENABLE_TGL)) != 0) {
			return B_NOT_SUPPORTED;
		}
	}
	if (!foundActivePipe)
		return B_NOT_SUPPORTED;

	// The PRM allocation table routes every non-empty pipe combination
	// through both DBUF slices. Keep the routing decision in the pure
	// validator so all 15 active-pipe combinations can be unit tested.
	uint32 dbufSliceMask
		= intel_tgl_basic_dbuf_slice_mask(activePipeMask);
	if ((dbufSliceMask & 1) != 0
		&& !enable_tgl_dbuf_slice(INTEL_DBUF_CTL_S1, INTEL_DBUF_CTL2_S1)) {
		return B_NOT_SUPPORTED;
	}
	if ((dbufSliceMask & 2) != 0
		&& !enable_tgl_dbuf_slice(INTEL_DBUF_CTL_S2, INTEL_DBUF_CTL2_S2)) {
		return B_NOT_SUPPORTED;
	}

	// MBUS ABox credits are global and not double-buffered.
	if (!program_tgl_mbus_abox_credits()
		|| !disable_tgl_bw_buddy()) {
		return B_NOT_SUPPORTED;
	}

	for (uint32 i = 0; i < 4; i++) {
		if (!activePipes[i])
			continue;
		const uint32 offset = pipeOffsets[i];

		// The per-pipe DBox is double-buffered and latches at the start of
		// vblank. Program it while the primary plane is blanked, then wait
		// for that pipe's own vblank before enabling scanout.
		const uint32 dboxRegister = INTEL_TGL_PIPE_MBUS_DBOX_CTL_A + offset;
		const uint32 dboxMask = (3UL << 14) | (0x1fUL << 8) | 0x0fUL;
		const uint32 dboxValue = (2UL << 14) | (12UL << 8) | 2UL;
		uint32 dbox = read32(dboxRegister);
		dbox = (dbox & (0x1ffUL << 16)) | dboxValue;
		write32(dboxRegister, dbox);
		if (!wait_for_tgl_pipe_vblank(offset)
			|| (read32(dboxRegister) & ((1UL << 31) | dboxMask))
				!= ((1UL << 31) | dboxValue)) {
			return B_NOT_SUPPORTED;
		}

		write32(INTEL_DISPLAY_A_PLANE_BUFFER_CONFIG + offset,
			intel_tgl_basic_plane_buffer_config(i));
		read32(INTEL_DISPLAY_A_PLANE_BUFFER_CONFIG + offset);

		// Level zero: 160 DBUF blocks and two lines.
		write32(INTEL_DISPLAY_A_PLANE_WATERMARK_0 + offset, 0x800080a0);
		read32(INTEL_DISPLAY_A_PLANE_WATERMARK_0 + offset);

		// Keep all higher-level (low-power) watermarks disabled.
		for (uint32 level = 1; level <= 7; level++) {
			uint32 watermark = INTEL_DISPLAY_A_PLANE_WATERMARK_0
				+ offset + level * 4;
			uint32 value = read32(watermark);
			if ((value & (1UL << 31)) != 0)
				write32(watermark, value & ~(1UL << 31));
			read32(watermark);
		}
	}

	return B_OK;
}


void
program_pipe_color_modes(uint32 colorMode)
{
	// All pipes get the same color mode
	if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_LAKE)) {
		const uint32 planeOffsets[] = {0, INTEL_PLANE_OFFSET,
			INTEL_PLANE_OFFSET * 2, INTEL_PLANE_OFFSET * 3};
		const uint32 generation
			= gInfo->shared_info->device_type.Generation();
		uint32 pipeCount = generation >= 12 ? 4 : 3;
		// Gen11+ extends the source format field down to bit 23. On
		// Tiger Lake / Alder Lake, PLANE_CTL[30:28] is the pipe-slice
		// arbitration slot count, not the legacy gamma enable bit. Gamma
		// control moved to PLANE_COLOR_CTL, so preserve those arbitration
		// bits when programming Gen12.
		uint32 controlMask = generation >= 11
			? (0x1fUL << 23) : DISPLAY_CONTROL_COLOR_MASK_SKY;
		if (generation < 12) {
			controlMask |= DISPLAY_CONTROL_GAMMA;
		} else {
			// Haiku's little-endian RGB32 framebuffer is BGRX. Alpha is
			// ignored by B_RGB32, so force the documented BGRX / ignored
			// alpha settings instead of inheriting arbitrary firmware state.
			controlMask |= (0x7fUL << 16);
		}
		for (uint32 i = 0; i < pipeCount && i < gInfo->pipe_count; i++) {
			if (gInfo->pipes[i] == NULL || !gInfo->pipes[i]->IsEnabled())
				continue;
			uint32 control = INTEL_DISPLAY_A_CONTROL + planeOffsets[i];
			write32(control, (read32(control) & ~controlMask) | colorMode);
			if (generation >= 12) {
				// On Tiger Lake, alpha mode moved from PLANE_CTL to
				// PLANE_COLOR_CTL. B_RGB32's unused alpha is ignored.
				uint32 colorControl = INTEL_DISPLAY_A_PLANE_COLOR_CONTROL
					+ planeOffsets[i];
				write32(colorControl, 0);
				read32(colorControl);
			}
		}
	} else {
		write32(INTEL_DISPLAY_A_CONTROL, (read32(INTEL_DISPLAY_A_CONTROL)
			& ~(DISPLAY_CONTROL_COLOR_MASK | DISPLAY_CONTROL_GAMMA))
			| colorMode);
		write32(INTEL_DISPLAY_B_CONTROL, (read32(INTEL_DISPLAY_B_CONTROL)
			& ~(DISPLAY_CONTROL_COLOR_MASK | DISPLAY_CONTROL_GAMMA))
			| colorMode);
	}
}


// #pragma mark - Pipe


Pipe::Pipe(pipe_index pipeIndex)
	:
	fHasTranscoder(false),
	fFDILink(NULL),
	fPanelFitter(NULL),
	fPipeIndex(pipeIndex),
	fPipeOffset(0),
	fPlaneOffset(0)
{
	switch (pipeIndex) {
		case INTEL_PIPE_B:
			TRACE("Pipe B.\n");
			fPipeOffset = 0x1000;
			fPlaneOffset = INTEL_PLANE_OFFSET;
			break;
		case INTEL_PIPE_C:
			TRACE("Pipe C.\n");
			fPipeOffset = 0x2000;
			fPlaneOffset = INTEL_PLANE_OFFSET * 2;
			break;
		case INTEL_PIPE_D:
			TRACE("Pipe D.\n");
			// Pipe D is at 0x73000 (offset 0x3000 from Pipe A).
			// 0x7f000 is the EDP transcoder block, not Pipe D.
			fPipeOffset = 0x3000;
			fPlaneOffset = 0x3000;
			break;
		default:
			TRACE("Pipe A.\n");
			break;
	}

	// IvyBridge: Analog + Digital Ports behind FDI (on northbridge)
	// Haswell: Only VGA behind FDI (on northbridge)
	// SkyLake: FDI gone. No more northbridge video.
	if ((gInfo->shared_info->pch_info != INTEL_PCH_NONE) &&
		(gInfo->shared_info->device_type.Generation() <= 8)) {
		TRACE("%s: Pipe is routed through FDI\n", __func__);

		// Program FDILink if PCH
		fFDILink = new(std::nothrow) FDILink(pipeIndex);
	}
	if (gInfo->shared_info->pch_info != INTEL_PCH_NONE) {
		// DDI also has transcoders
		fHasTranscoder = true;
		// Program gen5(+) style panelfitter as well (DDI has this as well..)
		fPanelFitter = new(std::nothrow) PanelFitter(pipeIndex);
	}

	TRACE("Pipe Base: 0x%" B_PRIxADDR " Plane Base: 0x%" B_PRIxADDR "\n",
			fPipeOffset, fPlaneOffset);
}


Pipe::~Pipe()
{
}


bool
Pipe::IsEnabled()
{
	CALLED();

	return (read32(INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset)
		& INTEL_PIPE_ENABLED) != 0;
}


void
Pipe::Configure(display_mode* mode)
{
	uint32 pipeControl = read32(INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset);

	// TODO: Haswell+ dithering changes.
	//if (gInfo->shared_info->device_type.Generation() >= 4) {
	//	pipeControl |= (INTEL_PIPE_DITHER_EN | INTEL_PIPE_DITHER_TYPE_SP);

	//Link bit depth: this should be globally known per FDI link (i.e. laptop panel 3x6, rest 3x8)
	//currently using BIOS preconfigured setup
	//pipeControl = (pipeControl & ~INTEL_PIPE_BPC_MASK) | INTEL_PIPE_BPC(INTEL_PIPE_8BPC);

	// TODO: CxSR downclocking?

	// TODO: Interlaced modes
	pipeControl = (pipeControl & ~(0x7 << 21)) | INTEL_PIPE_PROGRESSIVE;

	write32(INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset, pipeControl);
	read32(INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset);

	if (gInfo->shared_info->device_type.Generation() >= 6) {
		// According to SandyBridge modesetting sequence, pipe must be enabled
		// before PLL are configured.
		addr_t pipeReg = INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset;
		write32(pipeReg, read32(pipeReg) | INTEL_PIPE_ENABLED);
	}
}


void
Pipe::_ConfigureTranscoder(display_mode* target)
{
	CALLED();

	TRACE("%s: fPipeOffset: 0x%" B_PRIxADDR"\n", __func__, fPipeOffset);

	if (gInfo->shared_info->device_type.Generation() < 9) {
		// update timing (fPipeOffset bumps the DISPLAY_A to B when needed)
		write32(INTEL_TRANSCODER_A_HTOTAL + fPipeOffset,
			((uint32)(target->timing.h_total - 1) << 16)
			| ((uint32)target->timing.h_display - 1));
		write32(INTEL_TRANSCODER_A_HBLANK + fPipeOffset,
			((uint32)(target->timing.h_total - 1) << 16)
			| ((uint32)target->timing.h_display - 1));
		write32(INTEL_TRANSCODER_A_HSYNC + fPipeOffset,
			((uint32)(target->timing.h_sync_end - 1) << 16)
			| ((uint32)target->timing.h_sync_start - 1));

		write32(INTEL_TRANSCODER_A_VTOTAL + fPipeOffset,
			((uint32)(target->timing.v_total - 1) << 16)
			| ((uint32)target->timing.v_display - 1));
		write32(INTEL_TRANSCODER_A_VBLANK + fPipeOffset,
			((uint32)(target->timing.v_total - 1) << 16)
			| ((uint32)target->timing.v_display - 1));
		write32(INTEL_TRANSCODER_A_VSYNC + fPipeOffset,
			((uint32)(target->timing.v_sync_end - 1) << 16)
			| ((uint32)target->timing.v_sync_start - 1));

		#if 0
		// XXX: Is it ok to do these on non-digital?
		write32(INTEL_TRANSCODER_A_POS + fPipeOffset, 0);
		write32(INTEL_TRANSCODER_A_IMAGE_SIZE + fPipeOffset,
			((uint32)(target->timing.h_display - 1) << 16)
				| ((uint32)target->timing.v_display - 1));
		#endif
	} else {
		// on Skylake and later, timing is already done in ConfigureTimings()
	}
}


uint32
Pipe::TranscoderMode()
{
	if (gInfo->shared_info->device_type.Generation() < 9) {
		ERROR("%s: Don't know how to get transcoder mode on older generations\n", __func__);
		return 0;
	}

	TRACE("%s: trans conf reg: 0x%" B_PRIx32 "\n", __func__,
		read32(DDI_SKL_TRANS_CONF_A + fPipeOffset));
	TRACE("%s: trans DDI func ctl reg: 0x%" B_PRIx32 "\n", __func__,
		read32(PIPE_DDI_FUNC_CTL_A + fPipeOffset));
	uint32 value = (read32(PIPE_DDI_FUNC_CTL_A + fPipeOffset) & PIPE_DDI_MODESEL_MASK)
		>> PIPE_DDI_MODESEL_SHIFT;
	switch (value) {
		case PIPE_DDI_MODE_DVI:
			TRACE("%s: Transcoder uses DVI mode\n", __func__);
			break;
		case PIPE_DDI_MODE_DP_SST:
			TRACE("%s: Transcoder uses DP SST mode\n", __func__);
			break;
		case PIPE_DDI_MODE_DP_MST:
			TRACE("%s: Transcoder uses DP MST mode\n", __func__);
			break;
		default:
			TRACE("%s: Transcoder uses HDMI mode\n", __func__);
			break;
	}
	return value;
}


status_t
Pipe::SetFDILink(const display_timing& timing, uint32 linkBandwidth, uint32 lanes, uint32 bitsPerPixel)
{
	TRACE("%s: fPipeOffset: 0x%" B_PRIxADDR "\n", __func__, fPipeOffset);
	TRACE("%s: FDI/PIPE link reference clock is %gMhz\n", __func__, linkBandwidth / 1000.0f);
	TRACE("%s: FDI/PIPE M1 data before: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_DATA_M1 + fPipeOffset));
	TRACE("%s: FDI/PIPE N1 data before: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_DATA_N1 + fPipeOffset));
	TRACE("%s: FDI/PIPE M1 link before: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_LINK_M1 + fPipeOffset));
	TRACE("%s: FDI/PIPE N1 link before: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_LINK_N1 + fPipeOffset));

	if ((bitsPerPixel < 18) || (bitsPerPixel > 36)) {
		ERROR("%s: FDI/PIPE illegal colordepth set.\n", __func__);
		return B_ERROR;
	}
	TRACE("%s: FDI/PIPE link colordepth: %" B_PRIu32 "\n", __func__, bitsPerPixel);

	if (lanes > 4) {
		ERROR("%s: FDI/PIPE illegal number of lanes set.\n", __func__);
		return B_ERROR;
	}
	TRACE("%s: FDI/PIPE link with %" B_PRIx32 " lane(s) in use\n", __func__, lanes);

	//Setup Data M/N
	uint64 linkspeed = lanes * linkBandwidth * 8;
	uint64 ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	uint64 ret_m = timing.pixel_clock * ret_n * bitsPerPixel / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	//Set TU size bits (to default, max) before link training so that error detection works
	write32(PCH_FDI_PIPE_A_DATA_M1 + fPipeOffset, ret_m | FDI_PIPE_MN_TU_SIZE_MASK);
	write32(PCH_FDI_PIPE_A_DATA_N1 + fPipeOffset, ret_n);

	//Setup Link M/N
	linkspeed = linkBandwidth;
	ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	ret_m = timing.pixel_clock * ret_n / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	write32(PCH_FDI_PIPE_A_LINK_M1 + fPipeOffset, ret_m);
	//Writing Link N triggers all four registers to be activated also (on next VBlank)
	write32(PCH_FDI_PIPE_A_LINK_N1 + fPipeOffset, ret_n);

	TRACE("%s: FDI/PIPE M1 data after: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_DATA_M1 + fPipeOffset));
	TRACE("%s: FDI/PIPE N1 data after: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_DATA_N1 + fPipeOffset));
	TRACE("%s: FDI/PIPE M1 link after: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_LINK_M1 + fPipeOffset));
	TRACE("%s: FDI/PIPE N1 link after: 0x%" B_PRIx32 "\n", __func__, read32(PCH_FDI_PIPE_A_LINK_N1 + fPipeOffset));

	return B_OK;
}


void
Pipe::ConfigureScalePos(display_mode* target)
{
	CALLED();

	TRACE("%s: fPipeOffset: 0x%" B_PRIxADDR "\n", __func__, fPipeOffset);

	if (target == NULL) {
		ERROR("%s: Invalid display mode!\n", __func__);
		return;
	}

	if (gInfo->shared_info->device_type.Generation() < 6) {
		// FIXME check on which generations this register exists
		// (it appears it would be available only for cursor planes, not
		// display planes)
		// Since we set the plane to be the same size as the display, we can
		// just show it starting at top-left.
		write32(INTEL_DISPLAY_A_POS + fPipeOffset, 0);
	}

	// The only thing that really matters: set the image size and let the
	// panel fitter or the transcoder worry about the rest
	write32(INTEL_DISPLAY_A_PIPE_SIZE + fPipeOffset,
		((uint32)(target->timing.h_display - 1) << 16)
			| ((uint32)target->timing.v_display - 1));

	// Set the plane size as well while we're at it (this is independant, we
	// could have a larger plane and scroll through it).
	if ((gInfo->shared_info->device_type.Generation() <= 4)
		|| gInfo->shared_info->device_type.HasDDI()) {
		// This register is "reserved" on G35 and GMA965, but needed on
		// 945 (for which there is no public documentation), and likely on
		// earlier devices as well. Legacy primary planes encode width in
		// the upper half and height in the lower half. The universal-plane
		// PLANE_SIZE register used by Haswell+ DDI platforms instead follows
		// the documented height[28:16], width[12:0] layout.
		uint32 planeSize;
		if (gInfo->shared_info->device_type.Generation() >= 8) {
			planeSize = ((uint32)(target->timing.v_display - 1) << 16)
				| ((uint32)target->timing.h_display - 1);
		} else {
			planeSize = ((uint32)(target->timing.h_display - 1) << 16)
				| ((uint32)target->timing.v_display - 1);
		}
		write32(INTEL_DISPLAY_A_IMAGE_SIZE + fPipeOffset, planeSize);
	}
}


void
Pipe::ConfigureTimings(display_mode* target, bool hardware, port_index portIndex)
{
	CALLED();

	TRACE("%s(%d): fPipeOffset: 0x%" B_PRIxADDR"\n", __func__, hardware,
		fPipeOffset);

	if (target == NULL) {
		ERROR("%s: Invalid display mode!\n", __func__);
		return;
	}

	/* If using the transcoder, leave the display at its native resolution,
	 * and configure only the transcoder (panel fitting will match them
	 * together). */
	if (!fHasTranscoder || hardware)
	{
		// update timing (fPipeOffset bumps the DISPLAY_A to B when needed)
		// Note: on Skylake below registers are part of the transcoder
		write32(INTEL_DISPLAY_A_HTOTAL + fPipeOffset,
			((uint32)(target->timing.h_total - 1) << 16)
			| ((uint32)target->timing.h_display - 1));
		write32(INTEL_DISPLAY_A_HBLANK + fPipeOffset,
			((uint32)(target->timing.h_total - 1) << 16)
			| ((uint32)target->timing.h_display - 1));
		write32(INTEL_DISPLAY_A_HSYNC + fPipeOffset,
			((uint32)(target->timing.h_sync_end - 1) << 16)
			| ((uint32)target->timing.h_sync_start - 1));

		write32(INTEL_DISPLAY_A_VTOTAL + fPipeOffset,
			((uint32)(target->timing.v_total - 1) << 16)
			| ((uint32)target->timing.v_display - 1));
		write32(INTEL_DISPLAY_A_VBLANK + fPipeOffset,
			((uint32)(target->timing.v_total - 1) << 16)
			| ((uint32)target->timing.v_display - 1));
		write32(INTEL_DISPLAY_A_VSYNC + fPipeOffset,
			((uint32)(target->timing.v_sync_end - 1) << 16)
			| ((uint32)target->timing.v_sync_start - 1));
	}

	ConfigureScalePos(target);

	// transcoder is not applicable if eDP is targeted on Sandy- and IvyBridge
	if ((gInfo->shared_info->device_type.InGroup(INTEL_GROUP_SNB) ||
		 gInfo->shared_info->device_type.InGroup(INTEL_GROUP_IVB)) &&
		(portIndex == INTEL_PORT_A)) {
		return;
	}

	if (fHasTranscoder && hardware) {
		_ConfigureTranscoder(target);
	}
}


void
Pipe::ConfigureClocks(const pll_divisors& divisors, uint32 pixelClock,
	uint32 extraFlags)
{
	CALLED();

	addr_t pllDivisorA = INTEL_DISPLAY_A_PLL_DIVISOR_0;
	addr_t pllDivisorB = INTEL_DISPLAY_A_PLL_DIVISOR_1;
	addr_t pllControl = INTEL_DISPLAY_A_PLL;
	addr_t pllMD = INTEL_DISPLAY_A_PLL_MD;

	if (fPipeIndex == INTEL_PIPE_B) {
		pllDivisorA = INTEL_DISPLAY_B_PLL_DIVISOR_0;
		pllDivisorB = INTEL_DISPLAY_B_PLL_DIVISOR_1;
		pllControl = INTEL_DISPLAY_B_PLL;
		pllMD = INTEL_DISPLAY_B_PLL_MD;
	}

	// Disable DPLL first
	write32(pllControl, read32(pllControl) & ~DISPLAY_PLL_ENABLED);
	spin(150);

	float refFreq = gInfo->shared_info->pll_info.reference_frequency / 1000.0f;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_96x)) {
		float adjusted = ((refFreq * divisors.m) / divisors.n) / divisors.p;
		uint32 pixelMultiply = uint32(adjusted / (pixelClock / 1000.0f));
		write32(pllMD, (0 << 24) | ((pixelMultiply - 1) << 8));
	}

	// XXX: For now we assume no LVDS downclocking and program the same divisor
	// value to both divisor 0 (standard) and 1 (reduced divisor)
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_PIN)) {
		write32(pllDivisorA, (((1 << divisors.n) << DISPLAY_PLL_N_DIVISOR_SHIFT)
				& DISPLAY_PLL_IGD_N_DIVISOR_MASK)
			| (((divisors.m2 - 2) << DISPLAY_PLL_M2_DIVISOR_SHIFT)
				& DISPLAY_PLL_IGD_M2_DIVISOR_MASK));
		write32(pllDivisorB, (((1 << divisors.n) << DISPLAY_PLL_N_DIVISOR_SHIFT)
				& DISPLAY_PLL_IGD_N_DIVISOR_MASK)
			| (((divisors.m2 - 2) << DISPLAY_PLL_M2_DIVISOR_SHIFT)
				& DISPLAY_PLL_IGD_M2_DIVISOR_MASK));
	} else {
		write32(pllDivisorA, (((divisors.n - 2) << DISPLAY_PLL_N_DIVISOR_SHIFT)
				& DISPLAY_PLL_N_DIVISOR_MASK)
			| (((divisors.m1 - 2) << DISPLAY_PLL_M1_DIVISOR_SHIFT)
				& DISPLAY_PLL_M1_DIVISOR_MASK)
			| (((divisors.m2 - 2) << DISPLAY_PLL_M2_DIVISOR_SHIFT)
				& DISPLAY_PLL_M2_DIVISOR_MASK));
		write32(pllDivisorB, (((divisors.n - 2) << DISPLAY_PLL_N_DIVISOR_SHIFT)
				& DISPLAY_PLL_N_DIVISOR_MASK)
			| (((divisors.m1 - 2) << DISPLAY_PLL_M1_DIVISOR_SHIFT)
				& DISPLAY_PLL_M1_DIVISOR_MASK)
			| (((divisors.m2 - 2) << DISPLAY_PLL_M2_DIVISOR_SHIFT)
				& DISPLAY_PLL_M2_DIVISOR_MASK));
	}

	//note: bit DISPLAY_PLL_NO_VGA_CONTROL does not exist on IvyBridge and should be left
	//      zero there. It does not influence it though.
	uint32 pll = DISPLAY_PLL_ENABLED | DISPLAY_PLL_NO_VGA_CONTROL | extraFlags;

	if (gInfo->shared_info->device_type.Generation() >= 3) {
		// p1 divisor << 1 , 1-8
		if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_PIN)) {
			pll |= ((1 << (divisors.p1 - 1))
					<< DISPLAY_PLL_IGD_POST1_DIVISOR_SHIFT)
				& DISPLAY_PLL_IGD_POST1_DIVISOR_MASK;
		} else {
			pll |= ((1 << (divisors.p1 - 1))
					<< DISPLAY_PLL_POST1_DIVISOR_SHIFT)
				& DISPLAY_PLL_9xx_POST1_DIVISOR_MASK;
		//	pll |= ((divisors.p1 - 1) << DISPLAY_PLL_POST1_DIVISOR_SHIFT)
		//		& DISPLAY_PLL_9xx_POST1_DIVISOR_MASK;
		}

		// Also configure the FP0 divisor on SandyBridge
		if (gInfo->shared_info->device_type.Generation() == 6) {
			pll |= ((1 << (divisors.p1 - 1))
					<< DISPLAY_PLL_SNB_FP0_POST1_DIVISOR_SHIFT)
				& DISPLAY_PLL_SNB_FP0_POST1_DIVISOR_MASK;
		}

		if (divisors.p2 == 5 || divisors.p2 == 7)
			pll |= DISPLAY_PLL_DIVIDE_HIGH;

		if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_96x))
			pll |= 6 << DISPLAY_PLL_PULSE_PHASE_SHIFT;
	} else {
		if (divisors.p2 != 5 && divisors.p2 != 7)
			pll |= DISPLAY_PLL_DIVIDE_4X;

		pll |= DISPLAY_PLL_2X_CLOCK;

		// TODO: Is this supposed to be DISPLAY_PLL_IGD_POST1_DIVISOR_MASK??
		if (divisors.p1 > 2) {
			pll |= ((divisors.p1 - 2) << DISPLAY_PLL_POST1_DIVISOR_SHIFT)
				& DISPLAY_PLL_POST1_DIVISOR_MASK;
		} else
			pll |= DISPLAY_PLL_POST1_DIVIDE_2;
	}

	// Configure PLL while -keeping- it disabled
	//note: on older chipsets DISPLAY_PLL_NO_VGA_CONTROL probably enables the PLL and locks regs;
	//      on newer chipsets DISPLAY_PLL_ENABLED does this.
	write32(pllControl, pll & ~DISPLAY_PLL_ENABLED & ~DISPLAY_PLL_NO_VGA_CONTROL);
	read32(pllControl);
	spin(150);

	// enable pre-configured PLL (locks PLL settings directly blocking changes in this write even)
	write32(pllControl, pll);
	read32(pllControl);

	// Allow the PLL to warm up.
	spin(150);

	if (gInfo->shared_info->device_type.Generation() >= 6) {
		// SandyBridge has 3 transcoders, but only 2 PLLs. So there is a new
		// register which routes the PLL output to the transcoder that we need
		// to configure
		uint32 pllSel = read32(SNB_DPLL_SEL);
		TRACE("Old PLL selection: 0x%" B_PRIx32 "\n", pllSel);
		uint32 shift = 0;
		uint32 pllIndex = 0;

		// FIXME we assume that pipe A is used with transcoder A, and pipe B
		// with transcoder B, that may not always be the case
		if (fPipeIndex == INTEL_PIPE_A) {
			shift = 0;
			pllIndex = 0;
			TRACE("Route PLL A to transcoder A\n");
		} else if (fPipeIndex == INTEL_PIPE_B) {
			shift = 4;
			pllIndex = 1;
			TRACE("Route PLL B to transcoder B\n");
		} else {
			ERROR("Attempting to configure PLL for unhandled pipe");
			return;
		}

		// Mask out the previous PLL configuration for this transcoder
		pllSel &= ~(0xF << shift);

		// Set up the new configuration for this transcoder and enable it
		pllSel |= (8 | pllIndex) << shift;

		TRACE("New PLL selection: 0x%" B_PRIx32 "\n", pllSel);
		write32(SNB_DPLL_SEL, pllSel);
	}
}

void
Pipe::ConfigureClocksSKL(const skl_wrpll_params& wrpll_params, uint32 pixelClock,
	port_index pllForPort, uint32* pllSel)
{
	CALLED();

	//find our PLL as set by the BIOS
	uint32 portSel = read32(SKL_DPLL_CTRL2);
	*pllSel = 0xff;
	switch (pllForPort) {
	case INTEL_PORT_A:
		*pllSel = (portSel & 0x0006) >> 1;
		break;
	case INTEL_PORT_B:
		*pllSel = (portSel & 0x0030) >> 4;
		break;
	case INTEL_PORT_C:
		*pllSel = (portSel & 0x0180) >> 7;
		break;
	case INTEL_PORT_D:
		*pllSel = (portSel & 0x0c00) >> 10;
		break;
	case INTEL_PORT_E:
		*pllSel = (portSel & 0x6000) >> 13;
		break;
	default:
		TRACE("No port selected!\n");
		return;
	}
	TRACE("PLL selected is %" B_PRIx32 "\n", *pllSel);

	TRACE("Skylake DPLL_CFGCR1 0x%" B_PRIx32 "\n",
		read32(SKL_DPLL1_CFGCR1 + (*pllSel - 1) * 8));
	TRACE("Skylake DPLL_CFGCR2 0x%" B_PRIx32 "\n",
		read32(SKL_DPLL1_CFGCR2 + (*pllSel - 1) * 8));

	// only program PLL's that are in non-DP mode (otherwise the linkspeed sets refresh)
	portSel = read32(SKL_DPLL_CTRL1);
	if ((portSel & (1 << (*pllSel * 6 + 5))) && *pllSel) { // DPLL0 might only know DP mode
		// enable pgm on our PLL in case that's currently disabled
		write32(SKL_DPLL_CTRL1, portSel | (1 << (*pllSel * 6)));

		write32(SKL_DPLL1_CFGCR1 + (*pllSel - 1) * 8,
			1 << 31 |
			wrpll_params.dco_fraction << 9 |
			wrpll_params.dco_integer);
		write32(SKL_DPLL1_CFGCR2 + (*pllSel - 1) * 8,
			 wrpll_params.qdiv_ratio << 8 |
			 wrpll_params.qdiv_mode << 7 |
			 wrpll_params.kdiv << 5 |
			 wrpll_params.pdiv << 2 |
			 wrpll_params.central_freq);
		read32(SKL_DPLL1_CFGCR1 + (*pllSel - 1) * 8);
		read32(SKL_DPLL1_CFGCR2 + (*pllSel - 1) * 8);

		//assuming DPLL0 and 1 are already enabled by the BIOS if in use (LCPLL1,2 regs)

		spin(5);
		if (read32(SKL_DPLL_STATUS) & (1 << (*pllSel * 8))) {
			TRACE("Programmed PLL; PLL is locked\n");
		} else {
			TRACE("Programmed PLL; PLL did not lock\n");
		}
		TRACE("Skylake DPLL_CFGCR1 now: 0x%" B_PRIx32 "\n",
			read32(SKL_DPLL1_CFGCR1 + (*pllSel - 1) * 8));
		TRACE("Skylake DPLL_CFGCR2 now: 0x%" B_PRIx32 "\n",
			read32(SKL_DPLL1_CFGCR2 + (*pllSel - 1) * 8));
	} else {
		TRACE("PLL programming not needed, skipping.\n");
	}

	TRACE("Skylake DPLL_CTRL1: 0x%" B_PRIx32 "\n", read32(SKL_DPLL_CTRL1));
	TRACE("Skylake DPLL_CTRL2: 0x%" B_PRIx32 "\n", read32(SKL_DPLL_CTRL2));
	TRACE("Skylake DPLL_STATUS: 0x%" B_PRIx32 "\n", read32(SKL_DPLL_STATUS));
}

status_t
Pipe::QuiesceGen4()
{
	if (gInfo->shared_info->device_type.Generation() != 4
		|| (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_96x)
			&& !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_G4x))) {
		return B_NOT_SUPPORTED;
	}

	addr_t pipeReg = INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset;
	addr_t planeReg = INTEL_DISPLAY_A_CONTROL + fPlaneOffset;

	// G45 PRM Vol. 3, section 2.2.2: disable the plane before the pipe.
	uint32 planeControl = read32(planeReg);
	write32(planeReg, planeControl & ~DISPLAY_CONTROL_ENABLED);
	read32(planeReg);

	uint32 pipeControl = read32(pipeReg);
	if ((pipeControl & INTEL_PIPE_STATE) == 0
		&& (pipeControl & INTEL_PIPE_ENABLED) == 0) {
		return B_OK;
	}

	wait_for_vblank();
	if ((pipeControl & INTEL_PIPE_ENABLED) != 0) {
		write32(pipeReg, pipeControl & ~INTEL_PIPE_ENABLED);
		read32(pipeReg);
	}

	// PIPE_STATE is the hardware status indication that the pipe is
	// completely off. Do not release a scanout surface until it clears.
	for (uint32 elapsed = 0; elapsed < 50000; elapsed++) {
		if ((read32(pipeReg) & INTEL_PIPE_STATE) == 0)
			return B_OK;
		spin(1);
	}

	ERROR("%s: pipe %u did not reach pipe-off state\n", __func__,
		(uint32)fPipeIndex);
	return B_TIMED_OUT;
}


status_t
Pipe::EnableGen4()
{
	if (gInfo->shared_info->device_type.Generation() != 4
		|| (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_96x)
			&& !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_G4x))) {
		return B_NOT_SUPPORTED;
	}

	addr_t pipeReg = INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset;
	addr_t planeReg = INTEL_DISPLAY_A_CONTROL + fPlaneOffset;

	uint32 pipeControl = read32(pipeReg);
	if ((pipeControl & INTEL_PIPE_ENABLED) == 0) {
		write32(pipeReg, pipeControl | INTEL_PIPE_ENABLED);
		read32(pipeReg);
	}

	// Do not expose the plane until the pipe reports its active state.
	for (uint32 elapsed = 0; elapsed < 50000; elapsed++) {
		if ((read32(pipeReg) & INTEL_PIPE_STATE) != 0) {
			wait_for_vblank();
			uint32 planeControl = read32(planeReg)
				| DISPLAY_CONTROL_ENABLED;
			planeControl &= ~DISPLAY_CONTROL_TILE_MODE_MASK;
			write32(planeReg, planeControl);
			read32(planeReg);
			return B_OK;
		}
		spin(1);
	}

	ERROR("%s: pipe %u did not reach pipe-on state\n", __func__,
		(uint32)fPipeIndex);
	return B_TIMED_OUT;
}


void
Pipe::Enable(bool enable)
{
	CALLED();

	addr_t pipeReg = INTEL_DISPLAY_A_PIPE_CONTROL + fPipeOffset;
	addr_t planeReg = INTEL_DISPLAY_A_CONTROL + fPlaneOffset;

	// Planes always have to operate on an enabled pipe

	if (enable) {
		write32(pipeReg, read32(pipeReg) | INTEL_PIPE_ENABLED);
		wait_for_vblank();
		uint32 planeControl = read32(planeReg) | DISPLAY_CONTROL_ENABLED;
		planeControl &= ~DISPLAY_CONTROL_TILE_MODE_MASK;
		if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_ILK)) {
			// Iron Lake PRM Vol. 3 Part 2, DSPACNTR bit 14:
			// Trickle_Feed_Enable must always be programmed to 1.
			planeControl |= 1UL << 14;
		}
		if (gInfo->shared_info->device_type.Generation() >= 12) {
			// Unrotated, non-flipped, synchronous linear scanout only.
			planeControl &= ~((3u) | (1UL << 2) | (1UL << 3)
				| (3UL << 6) | (1UL << 8) | (1UL << 9)
				| (1UL << 13) | (1UL << 14) | (1UL << 5));
			// The CPU path does not program CCS or media tile-status
			// surfaces, so both display decompression modes must be off.
			planeControl &= ~((1UL << 15) | (1UL << 4));
		}
		write32(planeReg, planeControl);

		//Enable default display main watermarks
		if (gInfo->shared_info->pch_info == INTEL_PCH_CPT) {
			if (fPipeOffset == 0)
				write32(INTEL_DISPLAY_A_PIPE_WATERMARK, 0x0783818);
			else
				write32(INTEL_DISPLAY_B_PIPE_WATERMARK, 0x0783818);
		}
	} else {
		write32(planeReg, read32(planeReg) & ~DISPLAY_CONTROL_ENABLED);
		wait_for_vblank();
		//Sandy+: when link training is to be done re-enable this line but otherwise don't touch!
		//GMA(Q45): must disable PIPE or DPLL programming fails.
		if (gInfo->shared_info->device_type.Generation() <= 5) {
			write32(pipeReg, read32(pipeReg) & ~INTEL_PIPE_ENABLED);
		}
	}

	// flush the eventually cached PCI bus writes
	read32(INTEL_DISPLAY_A_BASE);
}
