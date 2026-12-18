/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INTEL_GEN12_SCANOUT_VALIDATION_H
#define INTEL_GEN12_SCANOUT_VALIDATION_H

#include <SupportDefs.h>
#include <stddef.h>

// Register snapshot for a Gen12+ universal primary plane. This is deliberately
// a pure validator: callers must supply values read from the actual display
// version's plane registers. It does not assume Gen12 GPU == display version 12.
struct intel_gen12_scanout_plane {
	uint32 control;
	uint32 surface;
	uint32 stride;
	uint32 offset;
	uint32 size;
	uint32 position;
	uint32 colorControl;
	uint32 watermark0;
	uint32 watermarkHigh[7];
	uint32 bufferConfig;
};

// RAWCLK_FREQ is programmed from the south-display fuse strap. The
// Tiger Lake encoding is integral MHz minus one, plus an optional rational
// fraction; 19.2 MHz is 19 + 1/5 and 24 MHz is integral.
inline uint32
intel_tgl_raw_clock_value(uint32 pchFuses)
{
	if ((pchFuses & (1u << 8)) != 0)
		return 23u << 16;
	return (18u << 16) | (1u << 11) | (4u << 26);
}


// The Tiger Lake pre-OS profile permits total downscaling up to 12.5%.
// The PRM defines total downscale as the product of horizontal and vertical
// scale factors; upscaling in either dimension contributes a factor of one.
// DP payload check for links using 8b/10b encoding. linkSymbolClockKHz
// is the 10-bit symbol clock in kHz (270000 for a 2.7-Gbit/s lane).
// Keep arithmetic in 64 bits because pixel clock is kHz and bpp is bits.
inline bool
intel_tgl_dp_link_bandwidth_is_sufficient(uint32 pixelClockKHz,
	uint32 bitsPerPixel, uint32 laneCount, uint32 linkSymbolClockKHz)
{
	if (pixelClockKHz == 0 || bitsPerPixel == 0 || laneCount == 0
		|| laneCount > 4 || linkSymbolClockKHz == 0) {
		return false;
	}
	uint64 requiredPayload = (uint64)pixelClockKHz * bitsPerPixel;
	uint64 availablePayload = (uint64)laneCount * linkSymbolClockKHz * 8;
	return requiredPayload <= availablePayload;
}


inline bool
intel_tgl_scaling_is_supported(uint32 sourceWidth, uint32 sourceHeight,
	uint32 destinationWidth, uint32 destinationHeight)
{
	if (sourceWidth == 0 || sourceHeight == 0
		|| destinationWidth == 0 || destinationHeight == 0) {
		return false;
	}
	uint64 horizontal = sourceWidth > destinationWidth
		? sourceWidth : destinationWidth;
	uint64 vertical = sourceHeight > destinationHeight
		? sourceHeight : destinationHeight;
	// Compare 8 * sourceArea <= 9 * destinationArea without
	// multiplying either 64-bit area by its scale factor. Each area fits
	// in uint64, but the additional multiplication can overflow for
	// adversarial dimensions supplied to this pure validation helper.
	uint64 sourceArea = horizontal * vertical;
	uint64 destinationArea = (uint64)destinationWidth * destinationHeight;
	if (sourceArea <= destinationArea)
		return true;
	return sourceArea - destinationArea <= destinationArea / 8;
}


// The lowest documented Tiger Lake CDCLK PLL output is 172.8 MHz.
// CDCLK_CTL stores frequency in U10.1 format (rounded to 0.5 MHz, minus 1).
// The driver currently reuses firmware's clock setup and must fail closed
// when the PLL is not enabled/locked or the configured clock is below that.
inline bool
intel_tgl_cdclk_state_is_ready(uint32 pllEnable, uint32 cdclkControl)
{
	if ((pllEnable & ((1u << 31) | (1u << 30)))
		!= ((1u << 31) | (1u << 30))
		|| (pllEnable & 0xff) == 0
		|| (cdclkControl & 0x7ff) < 344) {
		return false;
	}
	uint32 divider = (cdclkControl >> 22) & 3;
	return divider <= 1;
}

// Validate the active CDCLK PLL against the Tiger Lake PRM's complete
// ratio/divider/frequency table. DSSM[31:29] identifies the reference clock:
// 0 = 24 MHz, 1 = 19.2 MHz, 2 = 38.4 MHz. CDCLK_CTL[10:0] is
// U10.1 MHz minus one; CDCLK_CTL[23:22] encodes divide-by-1 or divide-by-2.
inline bool
intel_tgl_cdclk_configuration_is_valid(uint32 dssm, uint32 pllEnable,
	uint32 cdclkControl)
{
	if (!intel_tgl_cdclk_state_is_ready(pllEnable, cdclkControl))
		return false;

	struct cdclk_configuration {
		uint8 ratio;
		uint8 divider;
		uint16 frequency;
	};

	static const cdclk_configuration configurations19_2[] = {
		{18, 0, 344}, {20, 0, 383}, {32, 0, 613},
		{68, 1, 651}, {58, 0, 1112}, {68, 0, 1304}
	};
	static const cdclk_configuration configurations24[] = {
		{15, 0, 359}, {16, 0, 383}, {26, 0, 623},
		{54, 1, 647}, {46, 0, 1103}, {54, 0, 1295}
	};
	static const cdclk_configuration configurations38_4[] = {
		{9, 0, 344}, {10, 0, 383}, {16, 0, 613},
		{34, 1, 651}, {29, 0, 1112}, {34, 0, 1304}
	};

	const cdclk_configuration* configurations = NULL;
	uint32 count = 0;
	switch ((dssm >> 29) & 7) {
		case 0:
			configurations = configurations24;
			count = sizeof(configurations24) / sizeof(configurations24[0]);
			break;
		case 1:
			configurations = configurations19_2;
			count = sizeof(configurations19_2) / sizeof(configurations19_2[0]);
			break;
		case 2:
			configurations = configurations38_4;
			count = sizeof(configurations38_4) / sizeof(configurations38_4[0]);
			break;
		default:
			return false;
	}

	uint32 ratio = pllEnable & 0xff;
	uint32 divider = (cdclkControl >> 22) & 3;
	uint32 frequency = cdclkControl & 0x7ff;
	for (uint32 i = 0; i < count; i++) {
		if (configurations[i].ratio == ratio
			&& configurations[i].divider == divider
			&& configurations[i].frequency == frequency) {
			return true;
		}
	}
	return false;
}


// Intel Tiger Lake Display Engine PRM Vol. 12, "Display Voltage
// Frequency Switching". Inputs are in kHz. The highest DDI symbol
// clock is compared against 594 MHz; disabling a clock is treated as
// selecting its lowest frequency. This is a pure policy helper: the caller
// must account for every active DDI before requesting a voltage level.
inline uint32
intel_tgl_cdclk_voltage_level(uint32 cdclkKHz, uint32 maxDdiSymbolClockKHz)
{
	if (cdclkKHz <= 312000 && maxDdiSymbolClockKHz <= 594000)
		return 0;
	if (cdclkKHz <= 326400 && maxDdiSymbolClockKHz <= 594000)
		return 1;
	if (cdclkKHz <= 556800 && maxDdiSymbolClockKHz > 594000)
		return 2;
	return 3;
}


// Process/voltage-dependent Combo PHY compensation references from the
// Tiger Lake Display Engine PRM Vol. 12, page 391. PORT_COMP_DW3[28:24]
// selects the process and voltage bins. 0.85V dot-1 is explicitly N/A.
struct intel_tgl_procmon_values {
	uint32 dw1;
	uint32 dw9;
	uint32 dw10;
};

inline bool
intel_tgl_get_procmon_values(uint32 compDw3,
	intel_tgl_procmon_values& values)
{
	const uint32 process = (compDw3 >> 26) & 7;
	const uint32 voltage = (compDw3 >> 24) & 3;

	if (process > 1 || voltage > 2 || (voltage == 0 && process == 1))
		return false;

	if (voltage == 0) {
		values = {0x00000000, 0x62ab67bb, 0x51914f96};
	} else if (voltage == 1 && process == 0) {
		values = {0x00000000, 0x86e172c7, 0x77ca5eab};
	} else if (voltage == 1) {
		values = {0x00000000, 0x93f87fe1, 0x8ae871c5};
	} else if (process == 0) {
		values = {0x00000000, 0x98fa82dd, 0x89e46dc1};
	} else {
		values = {0x00440000, 0x9a00ab25, 0x8ae38ff1};
	}
	return true;
}


// Tiger Lake pipe power wells form a strict dependency chain. Pipe A
// requires PG1, B requires PG3, C requires PG4, and D requires PG5.
inline uint32
intel_tgl_required_power_well_for_pipe_mask(uint32 pipeMask)
{
	if ((pipeMask & ~0x0f) != 0)
		return 0;
	if ((pipeMask & (1u << 3)) != 0)
		return 5;
	if ((pipeMask & (1u << 2)) != 0)
		return 4;
	if ((pipeMask & (1u << 1)) != 0)
		return 3;
	return (pipeMask & 1u) != 0 ? 1 : 0;
}


// Alder Lake-P Display IP 13 DBUF slice policy. The masks use bit 0..3
// for the Display 13 zero-based DBUF slice IDs (S0..S3). DBUF_CTL register
// offsets retain the historical address ordering: index 0..3 maps to
// 0x45008, 0x44fe8, 0x44300, and 0x44304. Keep this translation explicit;
// do not infer the register offset from a pre-Display-13 S1..S4 label.
// The allocation table is transcribed from upstream i915 skl_watermark.c,
// whose source comment identifies BSpec 49255 as its authority. This is a
// pure policy helper: it does not power slices or program MBUS/DBUF registers. Unknown combinations fail closed.
// DBUF_CTL power handshake fields. POWER_REQUEST is software-owned;
// POWER_STATE is hardware status. Never infer an active request from STATE
// alone: firmware handoff can leave STATE=1 while REQUEST=0.
static const uint32 INTEL_ADLP_DBUF_POWER_REQUEST = 1u << 31;
static const uint32 INTEL_ADLP_DBUF_POWER_STATE = 1u << 30;


inline uint32
intel_adlp_dbuf_power_request_value(uint32 currentValue, bool enable)
{
	return enable ? currentValue | INTEL_ADLP_DBUF_POWER_REQUEST
		: currentValue & ~INTEL_ADLP_DBUF_POWER_REQUEST;
}


// Accept a power transition only when both the request and hardware state
// agree with the target. A stale POWER_STATE with no request is rejected.
inline bool
intel_adlp_dbuf_power_state_matches(uint32 registerValue, bool enabled)
{
	return ((registerValue & INTEL_ADLP_DBUF_POWER_REQUEST) != 0) == enabled
		&& ((registerValue & INTEL_ADLP_DBUF_POWER_STATE) != 0) == enabled;
}


// The ADL-P platform DBUF topology exposes four slices. This is the
// platform capability mask used by the i915 ADL-P display-info data; it is
// not a per-device fuse read. Keep it separate from allocation policy so a
// future SKU-specific hardware discovery path can narrow the mask safely.
inline uint32
intel_adlp_supported_dbuf_slice_mask()
{
	return 0x0f;
}


// Translate a Display 13 zero-based DBUF slice ID to its DBUF_CTL
// register offset. The addresses are unchanged from the older S1..S4 naming,
// but the Display 13 BSpec labels the same instances S0..S3.
inline bool
intel_adlp_dbuf_ctl_register_offset(uint32 sliceIndex, uint32& offset)
{
	static const uint32 offsets[] = {
		0x45008, 0x44fe8, 0x44300, 0x44304
	};
	if (sliceIndex >= sizeof(offsets) / sizeof(offsets[0]))
		return false;
	offset = offsets[sliceIndex];
	return true;
}


struct intel_adlp_dbuf_slice_entry {
	uint32 activePipes;
	bool joinMbus;
	uint8 pipeMasks[4];
};

inline uint32
intel_adlp_dbuf_slice_mask(uint32 pipeIndex, uint32 activePipes,
	bool joinMbus)
{
	static const intel_adlp_dbuf_slice_entry entries[] = {
		{1u << 0, true,  {0x0f, 0x00, 0x00, 0x00}},
		{1u << 1, true,  {0x00, 0x0f, 0x00, 0x00}},
		{1u << 0, false, {0x03, 0x00, 0x00, 0x00}},
		{1u << 1, false, {0x00, 0x0c, 0x00, 0x00}},
		{(1u << 0) | (1u << 1), false,
			{0x03, 0x0c, 0x00, 0x00}},
		{1u << 2, false, {0x00, 0x00, 0x0c, 0x00}},
		{(1u << 0) | (1u << 2), false,
			{0x03, 0x00, 0x0c, 0x00}},
		{(1u << 1) | (1u << 2), false,
			{0x00, 0x0c, 0x0c, 0x00}},
		{(1u << 0) | (1u << 1) | (1u << 2), false,
			{0x03, 0x0c, 0x0c, 0x00}},
		{1u << 3, false, {0x00, 0x00, 0x00, 0x03}},
		{(1u << 0) | (1u << 3), false,
			{0x03, 0x00, 0x00, 0x03}},
		{(1u << 1) | (1u << 3), false,
			{0x00, 0x0c, 0x00, 0x03}},
		{(1u << 0) | (1u << 1) | (1u << 3), false,
			{0x03, 0x0c, 0x00, 0x03}},
		{(1u << 2) | (1u << 3), false,
			{0x00, 0x00, 0x0c, 0x03}},
		{(1u << 0) | (1u << 2) | (1u << 3), false,
			{0x03, 0x00, 0x0c, 0x03}},
		{(1u << 1) | (1u << 2) | (1u << 3), false,
			{0x00, 0x0c, 0x0c, 0x03}},
		{(1u << 0) | (1u << 1) | (1u << 2) | (1u << 3), false,
			{0x03, 0x0c, 0x0c, 0x03}}
	};

	if (pipeIndex >= 4 || activePipes == 0 || (activePipes & ~0x0fu) != 0)
		return 0;

	for (uint32 i = 0; i < sizeof(entries) / sizeof(entries[0]); i++) {
		if (entries[i].activePipes == activePipes
			&& entries[i].joinMbus == joinMbus) {
			return entries[i].pipeMasks[pipeIndex];
		}
	}
	return 0;
}


// Linux i915's adlp_check_mbus_joined() selects the first DBUF-table row
// matching active_pipes. In the BSpec-derived ADL-P table, only single-pipe
// A and single-pipe B have joined-MBUS rows; every other supported topology
// selects unjoined MBUS. Unknown masks fail closed.
inline bool
intel_adlp_mbus_is_joined(uint32 activePipes)
{
	return activePipes == (1u << 0) || activePipes == (1u << 1);
}


// Encode the ADL-P Display 13 PIPE_MBUS_DBOX_CTL policy. Field positions
// and values follow i915's Display register definitions and its ADL-P
// Wa_22010947358 handling. This helper is limited to the ADL-P A/B pipe
// topology; it does not perform MMIO or establish that the DBUF/MBUS
// transition is safe to execute at runtime.
inline bool
intel_adlp_mbus_dbox_control_value(uint32 pipeIndex, uint32 activePipes,
	uint32& value)
{
	const uint32 adlpPipeMask = (1u << 0) | (1u << 1);
	if (pipeIndex >= 2 || (activePipes & ~adlpPipeMask) != 0
		|| (activePipes & (1u << pipeIndex)) == 0) {
		return false;
	}

	const bool joinedMbus = intel_adlp_mbus_is_joined(activePipes);
	const uint32 aCredit = joinedMbus ? 6 : 4;
	// MBUS_DBOX_B2B fields: MAX[24:20]=16, DELAY[19:17]=1,
	// REGULATE[16]=1. Credit fields: BW[15:14]=2, B[12:8]=8,
	// A[3:0]=4 or 6 per Wa_22010947358.
	value = (16u << 20) | (1u << 17) | (1u << 16)
		| (2u << 14) | (8u << 8) | aCredit;
	return true;
}


// Encode MBUS_CTL join/hash/pipe-select state for the ADL-P A/B topology.
// The register field positions are corroborated by upstream i915. Joining is
// valid only for a single active A or B pipe; dual-pipe operation uses 2x2
// hashing. pipeSelect is the transition-dependent A/B selector or 7 (NONE).
inline bool
intel_adlp_mbus_join_control_value(uint32 activePipes, uint32 pipeSelect,
	uint32& value)
{
	const uint32 adlpPipeMask = (1u << 0) | (1u << 1);
	const uint32 joinPipeSelectNone = 7;
	if (activePipes == 0 || (activePipes & ~adlpPipeMask) != 0
		|| (pipeSelect > 1 && pipeSelect != joinPipeSelectNone)
		|| (pipeSelect != joinPipeSelectNone
			&& (activePipes & (1u << pipeSelect)) == 0)) {
		return false;
	}

	uint32 control = pipeSelect << 26;
	if (intel_adlp_mbus_is_joined(activePipes))
		control |= (1u << 31) | (1u << 30);
	value = control;
	return true;
}


// Encode ADL-P's runtime DBUF minimum tracker-state-service ratio. This is
// distinct from DBUF_TRACKER_STATE_SERVICE (bits 23:19), whose initialization
// default must be preserved on Display 13. The runtime field is
// DBUF_MIN_TRACKER_STATE_SERVICE (bits 18:16) is a three-bit field.
// ADL-P's upstream policy uses field value 3 when MBUS is joined and 1
// when it is unjoined. Keep this platform-specific policy explicit; this
// helper encodes the field only and performs no MMIO.
inline uint32
intel_adlp_min_tracker_state_service_value(bool joinedMbus)
{
	return (joinedMbus ? 3u : 1u) << 16;
}


// Plan the two-phase DBUF slice transition around a DDB update. New slices
// are powered before allocations are moved; obsolete slices are powered down
// only after the DDB update. Masks are logical Display 13 DBUF slice IDs S0..S3, not MMIO offsets. The caller must translate each slice,
// issue the power request, and verify DBUF_POWER_STATE before proceeding.
struct intel_adlp_dbuf_transition {
	uint32 preDdbSlices;
	uint32 postDdbSlices;
	uint32 enableBeforeDdb;
	uint32 disableAfterDdb;
};

inline bool
intel_adlp_compute_dbuf_transition(uint32 oldSlices, uint32 newSlices,
	uint32 supportedSlices, intel_adlp_dbuf_transition& transition)
{
	if (supportedSlices == 0 || (oldSlices & ~supportedSlices) != 0
		|| (newSlices & ~supportedSlices) != 0) {
		return false;
	}

	transition.preDdbSlices = oldSlices | newSlices;
	transition.postDdbSlices = newSlices;
	transition.enableBeforeDdb = newSlices & ~oldSlices;
	transition.disableAfterDdb = oldSlices & ~newSlices;
	return true;
}

// Recovery policy for a failed DBUF power phase. A failed enable happens
// before DDB is changed: retain the old allocation and request the old slice
// mask again. A failed disable happens after DDB is changed: keep the new
// allocation valid and re-request power for the failed-to-disable slices.
// This is a policy result only; the caller must still verify every handshake.
struct intel_adlp_dbuf_recovery {
	uint32 requestSlices;
	uint32 requiredPoweredSlices;
	bool ddbMayProceed;
	bool preserveOldDdb;
	bool degraded;
};

inline bool
intel_adlp_compute_dbuf_recovery(uint32 oldSlices, uint32 newSlices,
	uint32 failedEnableSlices, uint32 failedDisableSlices,
	uint32 supportedSlices, intel_adlp_dbuf_recovery& recovery)
{
	if (supportedSlices == 0 || (oldSlices & ~supportedSlices) != 0
		|| (newSlices & ~supportedSlices) != 0
		|| (failedEnableSlices & ~(newSlices & ~oldSlices)) != 0
		|| (failedDisableSlices & ~(oldSlices & ~newSlices)) != 0
		|| (failedEnableSlices != 0 && failedDisableSlices != 0)) {
		return false;
	}

	if (failedEnableSlices != 0) {
		// DDB has not moved. Roll back all newly requested slices and leave
		// the old allocation untouched; never continue into DDB programming.
		recovery.requestSlices = oldSlices;
		recovery.requiredPoweredSlices = oldSlices;
		recovery.ddbMayProceed = false;
		recovery.preserveOldDdb = true;
		recovery.degraded = true;
		return true;
	}

	if (failedDisableSlices != 0) {
		// DDB already uses newSlices. Keep any slice whose shutdown failed
		// requested and powered; excess powered DBUF is safer than removing
		// a slice whose state is uncertain.
		recovery.requestSlices = newSlices | failedDisableSlices;
		recovery.requiredPoweredSlices = newSlices | failedDisableSlices;
		recovery.ddbMayProceed = true;
		recovery.preserveOldDdb = false;
		recovery.degraded = true;
		return true;
	}

	return false;
}



struct intel_adlp_ddb_entry {
	uint32 start; // MBUS-relative, end-exclusive DDB blocks
	uint32 end;
	uint32 absoluteStart; // global DBUF coordinates, end-exclusive
	uint32 absoluteEnd;
	uint32 mbusOffset;
};

// Compute one pipe's DDB range using the same width-weighted partitioning
// as i915 skl_crtc_allocate_ddb(). dbufSize and sliceCount are explicit
// hardware-derived geometry inputs; this helper does not assume ADL-P's
// total DBUF capacity. pipeWidths are horizontal active display widths.
inline bool
intel_adlp_compute_ddb_entry(uint32 pipeIndex, uint32 activePipes,
	bool joinMbus, const uint32 pipeWidths[4], uint32 dbufSize,
	uint32 sliceCount, intel_adlp_ddb_entry& entry)
{
	if (pipeIndex >= 4 || (activePipes & (1u << pipeIndex)) == 0
		|| pipeWidths == NULL || dbufSize == 0 || sliceCount == 0
		|| dbufSize % sliceCount != 0
		|| sliceCount != 4) {
		return false;
	}

	uint32 sliceMask = intel_adlp_dbuf_slice_mask(pipeIndex,
		activePipes, joinMbus);
	if (sliceMask == 0)
		return false;

	uint32 sliceSize = dbufSize / sliceCount;
	uint32 firstSlice = 0;
	uint32 lastSlice = 0;
	bool found = false;
	for (uint32 i = 0; i < sliceCount; i++) {
		if ((sliceMask & (1u << i)) != 0) {
			if (!found)
				firstSlice = i;
			lastSlice = i;
			found = true;
		}
	}
	if (!found)
		return false;

	uint32 rangeStart = firstSlice * sliceSize;
	uint32 rangeEnd = (lastSlice + 1) * sliceSize;
	uint32 mbusOffset = (sliceMask & 0x03) != 0
		? 0 : 2 * sliceSize;
	if (rangeEnd <= rangeStart || rangeEnd > dbufSize
		|| mbusOffset > rangeStart) {
		return false;
	}

	uint64 weightStart = 0;
	uint64 weightEnd = 0;
	uint64 weightTotal = 0;
	for (uint32 i = 0; i < 4; i++) {
		if ((activePipes & (1u << i)) == 0)
			continue;
		uint32 otherMask = intel_adlp_dbuf_slice_mask(i,
			activePipes, joinMbus);
		if (otherMask != sliceMask)
			continue;
		if (pipeWidths[i] == 0)
			return false;
		weightTotal += pipeWidths[i];
		if (i < pipeIndex)
			weightStart += pipeWidths[i];
		if (i <= pipeIndex)
			weightEnd += pipeWidths[i];
	}
	if (weightTotal == 0 || weightEnd <= weightStart)
		return false;

	uint64 rangeSize = rangeEnd - rangeStart;
	uint64 relativeStart = rangeSize * weightStart / weightTotal;
	uint64 relativeEnd = rangeSize * weightEnd / weightTotal;
	if (relativeEnd <= relativeStart
		|| relativeEnd > rangeSize) {
		return false;
	}

	entry.mbusOffset = mbusOffset;
	entry.start = rangeStart - mbusOffset + (uint32)relativeStart;
	entry.end = rangeStart - mbusOffset + (uint32)relativeEnd;
	entry.absoluteStart = mbusOffset + entry.start;
	entry.absoluteEnd = mbusOffset + entry.end;
	return entry.absoluteEnd <= dbufSize
		&& entry.absoluteStart < entry.absoluteEnd;
}


// Validate all active pipes' computed allocations in global DBUF coordinates.
// Adjacent end-exclusive ranges are valid; any overlap or unallocatable
// zero-width range rejects the topology.
inline bool
intel_adlp_ddb_allocations_are_valid(uint32 activePipes, bool joinMbus,
	const uint32 pipeWidths[4], uint32 dbufSize, uint32 sliceCount)
{
	if (activePipes == 0 || (activePipes & ~0x0fu) != 0
		|| pipeWidths == NULL) {
		return false;
	}

	intel_adlp_ddb_entry entries[4] = {};
	bool present[4] = {};
	for (uint32 i = 0; i < 4; i++) {
		if ((activePipes & (1u << i)) == 0)
			continue;
		if (!intel_adlp_compute_ddb_entry(i, activePipes, joinMbus,
				pipeWidths, dbufSize, sliceCount, entries[i])) {
			return false;
		}
		present[i] = true;
	}

	for (uint32 i = 0; i < 4; i++) {
		if (!present[i])
			continue;
		for (uint32 j = i + 1; j < 4; j++) {
			if (!present[j])
				continue;
			if (entries[i].absoluteStart < entries[j].absoluteEnd
				&& entries[j].absoluteStart < entries[i].absoluteEnd) {
				return false;
			}
		}
	}
	return true;
}



// Per-plane DDB allocations are contiguous, end-exclusive ranges. The cursor
// reservation is supplied by the caller because its minimum depends on the
// platform's watermark calculation and active-pipe count.
struct intel_adlp_plane_ddb_entry {
	uint32 start;
	uint32 end;
};

// Convert an MBUS-relative, end-exclusive software allocation into the
// Display 13 PLANE_BUF_CFG encoding (12-bit start, 12-bit inclusive end).
// Empty allocations are represented by zero, matching i915's writer.
inline bool
intel_adlp_encode_plane_ddb(const intel_adlp_plane_ddb_entry& entry,
	uint32& registerValue)
{
	if (entry.start == 0 && entry.end == 0) {
		registerValue = 0;
		return true;
	}
	if (entry.end <= entry.start || entry.start > 0x0fff
		|| entry.end > 0x1000) {
		return false;
	}

	registerValue = ((entry.end - 1) << 16) | entry.start;
	return true;
}


// Allocate caller-provided minimum DDB blocks at the highest watermark level
// that fits, then distribute remaining blocks in proportion to relative data
// rate. minimums is row-major [levelCount][planeCount]; cursorMinimums has one
// entry per level. The cursor receives a fixed tail reservation. This helper
// does not calculate watermark minima, cursor size, SAGV latency, or bandwidth.
inline bool
intel_adlp_allocate_plane_ddb(uint32 pipeStart, uint32 pipeEnd,
	uint32 cursorAllocation, uint32 planeCount, const uint32* minimums,
	const uint32* dataRates, uint32 levelCount,
	const uint32* cursorMinimums, uint32& selectedLevel,
	intel_adlp_plane_ddb_entry* planeEntries,
	intel_adlp_plane_ddb_entry& cursorEntry)
{
	if (pipeEnd <= pipeStart || planeCount == 0 || planeCount > 8
		|| minimums == NULL || dataRates == NULL || levelCount == 0
		|| levelCount > 8 || cursorMinimums == NULL
		|| planeEntries == NULL) {
		return false;
	}

	uint32 pipeSize = pipeEnd - pipeStart;
	if (cursorAllocation > pipeSize)
		return false;
	uint32 available = pipeSize - cursorAllocation;

	uint64 totalRate = 0;
	for (uint32 i = 0; i < planeCount; i++)
		totalRate += dataRates[i];

	uint32 level = levelCount;
	uint64 requiredPlanes = 0;
	while (level > 0) {
		level--;
		requiredPlanes = 0;
		for (uint32 i = 0; i < planeCount; i++)
			requiredPlanes += minimums[level * planeCount + i];
		if (cursorMinimums[level] <= cursorAllocation
			&& requiredPlanes <= available) {
			break;
		}
	}
	if (cursorMinimums[level] > cursorAllocation
		|| requiredPlanes > available) {
		return false;
	}

	uint32 cursorStart = pipeEnd - cursorAllocation;
	cursorEntry.start = cursorStart;
	cursorEntry.end = pipeEnd;

	uint32 remaining = available - (uint32)requiredPlanes;
	uint64 remainingRate = totalRate;
	uint32 start = pipeStart;
	for (uint32 i = 0; i < planeCount; i++) {
		uint32 extra = 0;
		if (dataRates[i] != 0 && remainingRate != 0) {
			uint64 share = (uint64)remaining * dataRates[i];
			uint64 quotient = share / remainingRate;
			if (share % remainingRate != 0)
				quotient++;
			extra = (uint32)quotient;
			if (extra > remaining)
				extra = remaining;
			remaining -= extra;
			remainingRate -= dataRates[i];
		}

		uint32 size = minimums[level * planeCount + i] + extra;
		planeEntries[i].start = start;
		planeEntries[i].end = start + size;
		start += size;
	}
	if (start > cursorStart
		|| (totalRate != 0 && (remaining != 0 || remainingRate != 0))) {
		return false;
	}

	selectedLevel = level;
	return true;
}


// Validate the hardware-SAGV watermark minima after the regular per-plane
// DDB partition has been selected. Display 13 uses dedicated SAGV WM0 and
// SAGV transition registers; these minima must fit each plane's actual
// allocation, including the cursor's separately reserved tail range.
// A failed WM0 fit makes SAGV ineligible. Transition WM is optional and is
// independently disabled if any active plane cannot satisfy its minimum.
inline bool
intel_adlp_sagv_ddb_allocations_are_valid(uint32 planeCount,
	const intel_adlp_plane_ddb_entry* planeEntries,
	const uint32* planeSagvMinimums,
	const uint32* planeTransitionMinimums,
	const intel_adlp_plane_ddb_entry& cursorEntry,
	uint32 cursorSagvMinimum, uint32 cursorTransitionMinimum,
	bool& sagvCanEnable, bool& transitionCanEnable)
{
	sagvCanEnable = false;
	transitionCanEnable = false;
	if (planeCount == 0 || planeCount > 8 || planeEntries == NULL
		|| planeSagvMinimums == NULL || planeTransitionMinimums == NULL
		|| cursorEntry.end <= cursorEntry.start) {
		return false;
	}

	uint32 cursorSize = cursorEntry.end - cursorEntry.start;
	// Validate the complete allocation set before returning a policy result;
	// callers must not be able to hide malformed plane ranges behind a
	// cursor watermark that merely makes SAGV ineligible.
	for (uint32 i = 0; i < planeCount; i++) {
		if (planeEntries[i].end <= planeEntries[i].start)
			return false;
		if (planeEntries[i].start < cursorEntry.end
			&& cursorEntry.start < planeEntries[i].end) {
			return false;
		}
		for (uint32 j = i + 1; j < planeCount; j++) {
			if (planeEntries[j].end <= planeEntries[j].start)
				return false;
			if (planeEntries[i].start < planeEntries[j].end
				&& planeEntries[j].start < planeEntries[i].end) {
				return false;
			}
		}
	}

	if (cursorSagvMinimum == 0 || cursorSagvMinimum > cursorSize)
		return true;

	bool allTransitionFit = cursorTransitionMinimum != 0
		&& cursorTransitionMinimum <= cursorSize;
	bool anyTransition = cursorTransitionMinimum != 0;
	for (uint32 i = 0; i < planeCount; i++) {
		uint32 size = planeEntries[i].end - planeEntries[i].start;
		if (planeSagvMinimums[i] == 0
			|| planeSagvMinimums[i] > size) {
			return true;
		}
		if (planeTransitionMinimums[i] != 0)
			anyTransition = true;
		if (planeTransitionMinimums[i] == 0
			|| planeTransitionMinimums[i] > size) {
			allTransitionFit = false;
		}
	}

	sagvCanEnable = true;
	transitionCanEnable = anyTransition && allTransitionFit;
	return true;
}



// Display 13 watermark result after latency/method selection. All fixed-point
// inputs are unsigned 16.16 DDB blocks. Latency tables and method selection
// are deliberately outside this helper and must be platform-qualified.
struct intel_adlp_wm_result {
	uint32 blocks;
	uint32 lines;
	uint32 minimumDdbBlocks;
};

inline bool
intel_adlp_select_wm_method(uint32 planePixelRate, uint32 cpp,
	uint32 latencyUs, uint32 dbufBlockSize, uint32 pipeHtotal,
	uint32 planeBytesPerLine, uint32 planeBlocksPerLine16_16,
	uint32 lineTimeUs, bool yTiled, uint32 yTileMinimum16_16,
	uint32& selectedResult16_16);

inline bool
intel_adlp_compute_wm_result(uint32 selectedResult16_16,
	uint32 planeBlocksPerLine16_16, uint32 yMinScanlines,
	bool yTiled, intel_adlp_wm_result& result);

inline bool
intel_adlp_cursor_ddb_allocation(uint32 activePipeCount,
	uint32 calculatedMinimum, uint32& allocation);


// ADL-P has hardware SAGV watermark registers (Display IP 13). Its SAGV
// watermark is calculated using level-0 memory latency plus the SAGV block
// time read from PCODE. Keep acquisition separate: zero means unavailable.
inline bool
intel_adlp_sagv_latency(uint32 level0LatencyUs, uint32 sagvBlockTimeUs,
	uint32& latencyUs)
{
	if (level0LatencyUs == 0 || sagvBlockTimeUs == 0
		|| level0LatencyUs > UINT32_MAX - sagvBlockTimeUs) {
		return false;
	}
	latencyUs = level0LatencyUs + sagvBlockTimeUs;
	return true;
}


// Compute a cursor watermark with the same method/result policy as any
// other linear plane. The caller supplies the cursor's platform width and
// per-line DBUF geometry; ARGB8888 is fixed at four bytes per pixel.
inline bool
intel_adlp_compute_cursor_wm(uint32 cursorWidth, uint32 planePixelRate,
	uint32 latencyUs, uint32 dbufBlockSize, uint32 pipeHtotal,
	uint32 lineTimeUs, uint32 planeBlocksPerLine16_16,
	intel_adlp_wm_result& result)
{
	if (cursorWidth == 0 || cursorWidth > UINT32_MAX / 4)
		return false;
	uint32 selectedResult;
	uint32 bytesPerLine = cursorWidth * 4;
	return intel_adlp_select_wm_method(planePixelRate, 4, latencyUs,
		dbufBlockSize, pipeHtotal, bytesPerLine,
		planeBlocksPerLine16_16, lineTimeUs, false, 0,
		selectedResult)
		&& intel_adlp_compute_wm_result(selectedResult,
			planeBlocksPerLine16_16, 0, false, result);
}


// Run the cursor watermark calculation for each of the six ADL-P latency
// levels, retaining the last valid level's minimum DDB requirement as i915
// does. A level with invalid/zero latency terminates the usable sequence.
inline bool
intel_adlp_compute_cursor_ddb_allocation(uint32 activePipeCount,
	uint32 cursorWidth, uint32 planePixelRate, const uint32* latencies,
	uint32 levelCount, uint32 dbufBlockSize, uint32 pipeHtotal,
	uint32 lineTimeUs, uint32 planeBlocksPerLine16_16,
	uint32& allocation)
{
	if (latencies == NULL || levelCount == 0 || levelCount > 8)
		return false;

	uint32 calculatedMinimum = 0;
	bool haveValidLevel = false;
	for (uint32 level = 0; level < levelCount; level++) {
		intel_adlp_wm_result result = {};
		if (!intel_adlp_compute_cursor_wm(cursorWidth, planePixelRate,
				latencies[level], dbufBlockSize, pipeHtotal,
				lineTimeUs, planeBlocksPerLine16_16, result)) {
			break;
		}
		calculatedMinimum = result.minimumDdbBlocks;
		haveValidLevel = true;
	}
	if (!haveValidLevel)
		return false;
	return intel_adlp_cursor_ddb_allocation(activePipeCount,
		calculatedMinimum, allocation);
}


// i915 reserves the cursor at the end of each pipe's DDB allocation.
inline bool
intel_adlp_cursor_ddb_allocation(uint32 activePipeCount,
	uint32 calculatedMinimum, uint32& allocation)
{
	if (activePipeCount == 0 || activePipeCount > 4)
		return false;
	uint32 floor = activePipeCount == 1 ? 32 : 8;
	allocation = calculatedMinimum > floor ? calculatedMinimum : floor;
	return true;
}


// Calculate Display 13 SAGV WM0 and optional transition WM from caller-derived
// latency and plane geometry. Transition WM is valid only when IPC/transition
// watermark enablement has been independently confirmed. ADL-P CPU scanout
// is linear, so no Y-tile transition adjustment applies.
inline bool
intel_adlp_compute_sagv_wm(uint32 level0LatencyUs, uint32 sagvBlockTimeUs,
	uint32 planePixelRate, uint32 cpp, uint32 dbufBlockSize,
	uint32 pipeHtotal, uint32 planeBytesPerLine,
	uint32 planeBlocksPerLine16_16, uint32 lineTimeUs,
	bool transitionWatermarkEnabled, intel_adlp_wm_result& sagvWm,
	uint32& transitionBlocks, uint32& transitionMinimumDdbBlocks)
{
	uint32 latencyUs;
	if (!intel_adlp_sagv_latency(level0LatencyUs, sagvBlockTimeUs,
			latencyUs)) {
		return false;
	}

	uint32 selectedResult;
	if (!intel_adlp_select_wm_method(planePixelRate, cpp, latencyUs,
			dbufBlockSize, pipeHtotal, planeBytesPerLine,
			planeBlocksPerLine16_16, lineTimeUs, false, 0,
			selectedResult)
		|| !intel_adlp_compute_wm_result(selectedResult,
			planeBlocksPerLine16_16, 0, false, sagvWm)) {
		return false;
	}

	transitionBlocks = 0;
	transitionMinimumDdbBlocks = 0;
	if (!transitionWatermarkEnabled)
		return true;

	// Display 11+: transition offset is 4 minimum + 10 configurable.
	// Result Blocks includes the mandatory +1, so add 14 to that value.
	if (sagvWm.blocks > UINT32_MAX - 14)
		return false;
	transitionBlocks = sagvWm.blocks + 14;
	if (transitionBlocks == UINT32_MAX)
		return false;
	transitionMinimumDdbBlocks = transitionBlocks + 1;
	if (transitionMinimumDdbBlocks < sagvWm.minimumDdbBlocks)
		transitionMinimumDdbBlocks = sagvWm.minimumDdbBlocks;
	return true;
}


// Calculate and select the two SKL-family watermark methods for the
// Display IP 13 policy. All rates are pixels/kHz; latency and line time
// are microseconds; block size is bytes; planeBlocksPerLine is unsigned
// 16.16. This deliberately accepts measured/caller-derived geometry and
// latency rather than embedding unverified ADL-P platform values.
// Decode the two GEN9_PCODE_READ_MEM_LATENCY response dwords and apply
// the common i915 latency sanitization. The caller must have successfully
// completed both mailbox transactions before calling this pure helper.
// ADL-P uses multiplier 1 and a 3us read-latency adjustment (Display 12+).
inline bool
intel_adlp_decode_wm_latencies(uint32 firstResponse, uint32 secondResponse,
	uint32 numLevels, uint32 readLatencyUs, bool adjustLevel0,
	uint32* latencies)
{
	if (latencies == NULL || (numLevels != 6 && numLevels != 8)
		|| readLatencyUs == 0) {
		return false;
	}

	// The caller allocates exactly numLevels entries. Do not write the
	// unused high fields from the second response for six-level platforms.
	for (uint32 level = 0; level < numLevels; level++) {
		uint32 response = level < 4 ? firstResponse : secondResponse;
		latencies[level] = (response >> ((level & 3) * 8)) & 0xff;
	}

	uint32 validLevels = numLevels;
	for (uint32 level = 1; level < validLevels; level++) {
		if (latencies[level] == 0) {
			for (uint32 i = level + 1; i < validLevels; i++)
				latencies[i] = 0;
			validLevels = level;
			break;
		}
	}

	if (latencies[0] == 0) {
		for (uint32 level = 0; level < validLevels; level++) {
			if (latencies[level] > UINT32_MAX - readLatencyUs)
				return false;
			latencies[level] += readLatencyUs;
		}
	}

	if (adjustLevel0) {
		if (latencies[0] == UINT32_MAX)
			return false;
		latencies[0]++;
	}

	return true;
}


inline bool
intel_adlp_select_wm_method(uint32 planePixelRate, uint32 cpp,
	uint32 latencyUs, uint32 dbufBlockSize, uint32 pipeHtotal,
	uint32 planeBytesPerLine, uint32 planeBlocksPerLine16_16,
	uint32 lineTimeUs, bool yTiled, uint32 yTileMinimum16_16,
	uint32& selectedResult16_16)
{
	if (planePixelRate == 0 || cpp == 0 || latencyUs == 0
		|| dbufBlockSize == 0 || pipeHtotal == 0
		|| planeBytesPerLine == 0 || planeBlocksPerLine16_16 == 0
		|| lineTimeUs == 0) {
		return false;
	}

	uint64 method1Numerator = (uint64)latencyUs * planePixelRate;
	if (method1Numerator > UINT64_MAX / cpp)
		return false;
	method1Numerator *= cpp;
	if (method1Numerator > (UINT64_MAX >> 16))
		return false;
	method1Numerator <<= 16;
	uint64 method1Denominator = (uint64)1000 * dbufBlockSize;
	uint64 method1 = method1Numerator / method1Denominator;
	// Display version 10+ adds one block to Method 1.
	method1 += 1u << 16;
	if (method1 > UINT32_MAX)
		return false;

	uint64 method2Numerator = (uint64)latencyUs * planePixelRate;
	uint64 method2Denominator = (uint64)pipeHtotal * 1000;
	uint64 lineCount = method2Numerator / method2Denominator;
	if (method2Numerator % method2Denominator != 0)
		lineCount++;
	if (lineCount > UINT32_MAX
		|| lineCount * planeBlocksPerLine16_16 > UINT32_MAX) {
		return false;
	}
	uint32 method2 = (uint32)(lineCount * planeBlocksPerLine16_16);

	if (yTiled) {
		selectedResult16_16 = method2 > yTileMinimum16_16
			? method2 : yTileMinimum16_16;
	} else if (((uint64)cpp * pipeHtotal / dbufBlockSize < 1)
		&& (planeBytesPerLine / dbufBlockSize < 1)) {
		selectedResult16_16 = method2;
	} else if (latencyUs >= lineTimeUs) {
		selectedResult16_16 = method2;
	} else {
		selectedResult16_16 = (uint32)method1;
	}
	return selectedResult16_16 != 0;
}


inline bool
intel_adlp_compute_wm_result(uint32 selectedResult16_16,
	uint32 planeBlocksPerLine16_16, uint32 yMinScanlines,
	bool yTiled, intel_adlp_wm_result& result)
{
	if (selectedResult16_16 == 0 || planeBlocksPerLine16_16 == 0
		|| (yTiled && yMinScanlines == 0)) {
		return false;
	}

	uint64 blocks64 = ((uint64)selectedResult16_16 + 0xffff) >> 16;
	// Both operands are 16.16 values, so their scale cancels. This is
	// div_round_up_fixed16(selectedResult, planeBlocksPerLine) from i915.
	uint64 lines64 = ((uint64)selectedResult16_16
		+ planeBlocksPerLine16_16 - 1) / planeBlocksPerLine16_16;
	if (blocks64 > UINT32_MAX || lines64 > UINT32_MAX)
		return false;

	// Display IP 13 is below Display 30: Result Blocks is the rounded-up
	// Selected Result plus one additional block.
	if (blocks64 == UINT32_MAX)
		return false;
	blocks64++;
	uint32 blocks = (uint32)blocks64;
	uint32 lines = (uint32)lines64;
	// Display 13 uses line-based watermarks at every level. At least one
	// complete line of DDB blocks must be reserved when line mode is active.
	// Display 13's Result Blocks must hold at least one complete line.
	uint64 oneLineBlocks = ((uint64)planeBlocksPerLine16_16 + 0xffff) >> 16;
	if (oneLineBlocks > blocks)
		blocks = (uint32)oneLineBlocks;

	// Display IP 13 supports 8-bit watermark line counts (0..255).
	if (lines > 255)
		return false;

	uint64 minimum = blocks;
	if (yTiled) {
		uint32 remainder = lines % yMinScanlines;
		uint64 extraLines = remainder == 0 ? yMinScanlines
			: (uint64)yMinScanlines * 2 - remainder;
		uint64 tiledLines = (uint64)lines + extraLines;
		if (tiledLines > (UINT64_MAX - 0xffff)
			/ planeBlocksPerLine16_16) {
			return false;
		}
		uint64 tiledMinimum = (tiledLines * planeBlocksPerLine16_16
			+ 0xffff) >> 16;
		if (tiledMinimum > minimum)
			minimum = tiledMinimum;
	} else {
		minimum = (uint64)blocks + (blocks + 9) / 10;
	}

	// BSpec's allocation comparison is strict: minimum DDB allocation must
	// exceed Result Blocks, so reserve one additional block.
	minimum++;
	if (minimum > UINT32_MAX)
		return false;

	result.blocks = blocks;
	result.lines = lines;
	result.minimumDdbBlocks = (uint32)minimum;
	return true;
}

// Intel's pre-OS basic profile reserves a non-overlapping 160-block
// range for each primary plane. PLANE_BUF_CFG stores inclusive end/start.
inline uint32
intel_tgl_basic_plane_buffer_config(uint32 pipeIndex)
{
	const uint32 configs[] = {
		0x009f0000, 0x013f00a0, 0x01df0140, 0x027f01e0
	};
	return pipeIndex < 4 ? configs[pipeIndex] : 0;
}


// Intel's Tiger Lake basic pre-OS allocation table requires both DBUF
// slices for every non-empty pipe combination.
inline uint32
intel_tgl_basic_dbuf_slice_mask(uint32 pipeMask)
{
	return (pipeMask & 0x0f) == 0 || (pipeMask & ~0x0f) != 0 ? 0 : 3;
}


inline bool
intel_gen12_scanout_is_valid(const intel_gen12_scanout_plane& plane,
	uint32 enabledMask, uint32 tileModeMask, uint32 rotationMask,
	uint32 formatMask, uint32 expectedFormat, uint32 expectedSurface,
	uint32 expectedStride, uint32 expectedOffset, uint32 expectedSize,
	uint32 expectedPosition, uint32 bytesPerPixel, uint32 surfaceAlignment,
	uint32 maximumStrideBytes, uint64 surfaceSize, uint32 pitch)
{
	if ((plane.control & enabledMask) == 0 || bytesPerPixel == 0
		|| surfaceAlignment < 4096
		|| (surfaceAlignment & (surfaceAlignment - 1)) != 0
		|| maximumStrideBytes < 64
		|| plane.stride > (maximumStrideBytes > 32 * 1024 ? 0xfff : 0x7ff)
		|| pitch == 0 || surfaceSize == 0)
		return false;

	// Gen12 linear PLANE_STRIDE is expressed in 64-byte cache-line units.
	// Tiling and rotation are deliberately unsupported by this CPU renderer.
	// Render and media decompression require auxiliary CCS / tile-status
	// surfaces which this CPU renderer does not own or validate.
	if ((plane.control & tileModeMask) != 0
		|| (plane.control & rotationMask) != 0
		|| (plane.control & ((1UL << 15) | (1UL << 14) | (1UL << 13) | (1UL << 9)
			| (1UL << 8) | (3UL << 6) | (1UL << 5) | (1UL << 4)
			| (1UL << 3)
			| (1UL << 2))) != 0
		|| (plane.control & formatMask) != expectedFormat
		|| (plane.surface & (surfaceAlignment - 1)) != 0
		|| plane.surface != expectedSurface
		|| plane.stride != expectedStride
		|| plane.offset != expectedOffset
		|| plane.size != expectedSize
		|| plane.position != expectedPosition
		|| plane.colorControl != 0)
		return false;

	// Tiger Lake display version 12 uses 11-bit DBUF fields; Alder Lake
	// display version 13 widens the allocation and watermark fields to 12.
	const uint32 dbufFieldMask
		= maximumStrideBytes > 32 * 1024 ? 0xfff : 0x7ff;
	const uint32 watermarkLines = (plane.watermark0 >> 14) & 0x1f;
	const uint32 watermarkBlocks = plane.watermark0 & dbufFieldMask;
	if ((plane.watermark0 & (1UL << 31)) == 0
		|| watermarkLines == 0 || watermarkBlocks == 0)
		return false;
	// Intel's Tiger Lake basic pre-OS mode uses 160 blocks and two lines
	// for level zero, and disables all higher-level watermarks.
	if (maximumStrideBytes == 32 * 1024
		&& (watermarkBlocks < 160 || watermarkLines < 2))
		return false;
	for (uint32 i = 0; i < 7; i++) {
		if ((plane.watermarkHigh[i] & (1UL << 31)) != 0)
			return false;
	}

	uint64 strideBytes = (uint64)plane.stride * 64;
	if (strideBytes != pitch || strideBytes > maximumStrideBytes
		|| strideBytes < (uint64)bytesPerPixel)
		return false;

	uint32 x = plane.offset & 0xffff;
	uint32 y = plane.offset >> 16;
	uint32 width = (plane.size & 0xffff) + 1;
	uint32 height = (plane.size >> 16) + 1;
	uint64 xBytes = (uint64)x * bytesPerPixel;
	uint64 rowBytes = (uint64)width * bytesPerPixel;
	if (xBytes >= pitch || rowBytes > pitch - xBytes
		|| (uint64)y + height > UINT32_MAX
		|| (uint64)y * pitch + xBytes >= surfaceSize)
		return false;

	// Validate the complete fetched rectangle, not only its top-left byte.
	// The last row and right edge must remain within the CPU-mapped surface.
	uint64 lastRow = ((uint64)y + height - 1) * pitch;
	if (lastRow > surfaceSize || xBytes > surfaceSize - lastRow
		|| rowBytes > surfaceSize - lastRow - xBytes)
		return false;

	// Level-zero watermark demand must fit inside the DBUF range reserved
	// for this plane. PLANE_BUF_CFG start/end values are inclusive.
	uint32 bufferStart = plane.bufferConfig & dbufFieldMask;
	uint32 bufferEnd = (plane.bufferConfig >> 16) & dbufFieldMask;
	if (bufferStart > bufferEnd
		|| watermarkBlocks > bufferEnd - bufferStart + 1)
		return false;

	return true;
}

#endif // INTEL_GEN12_SCANOUT_VALIDATION_H
