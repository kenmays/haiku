/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include "haswell_watermark.h"

#include <stdio.h>


static int32 sFailures = 0;


#define CHECK(name, expression) \
	do { \
		if (!(expression)) { \
			printf("FAIL: %s\n", name); \
			sFailures++; \
		} \
	} while (0)


int
main()
{
	haswell_sprite_watermark watermark = {};

	CHECK("reject zero pixel rate",
		haswell_compute_sprite_watermark(0, 2200, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero horizontal total",
		haswell_compute_sprite_watermark(148500, 0, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero source width",
		haswell_compute_sprite_watermark(148500, 2200, 0, 4, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject zero bytes per pixel",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 0, 75,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);
	CHECK("reject missing SSKPD memory latency",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 4, 0,
			watermark) == HASWELL_WATERMARK_INVALID_ARGUMENT);

	CHECK("reject overflowing intermediate arithmetic",
		haswell_compute_sprite_watermark(0xffffffffU, 0xffffffffU,
			0xffffffffU, 0xffffffffU, 0xffffffffU, watermark)
			== HASWELL_WATERMARK_OVERFLOW);

	uint32 lineTime = 0;
	CHECK("calculate WM_LINETIME in eighth-microsecond units",
		haswell_compute_watermark_line_time(148500, 2200, lineTime)
			&& lineTime == 119);
	CHECK("reject WM_LINETIME field overflow",
		!haswell_compute_watermark_line_time(1, 65535, lineTime));
	CHECK("reject zero pixel rate for WM_LINETIME",
		!haswell_compute_watermark_line_time(0, 2200, lineTime));

	bool levelFits[5] = { true, true, true, true, true };
	uint32 rawLatencies[5] = { 10, 5, 6, 7, 8 };
	haswell_watermark_lp_selection lpSelection = {};
	CHECK("select all LP levels when level 4 fits",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection)
			&& lpSelection.enabled[0] && lpSelection.enabled[1]
			&& lpSelection.enabled[2]
			&& lpSelection.memoryLevel[0] == 1
			&& lpSelection.memoryLevel[1] == 3
			&& lpSelection.memoryLevel[2] == 4
			&& lpSelection.latencyField[0] == 10
			&& lpSelection.latencyField[1] == 14
			&& lpSelection.latencyField[2] == 16);
	CHECK("A-step uses raw SSKPD latency values",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, true,
			lpSelection)
			&& lpSelection.latencyField[0] == 5
			&& lpSelection.latencyField[1] == 7
			&& lpSelection.latencyField[2] == 8);
	levelFits[4] = true;
	rawLatencies[4] = 64;
	CHECK("fall back when level-4 latency field is unencodable",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection)
			&& lpSelection.enabled[1] && lpSelection.enabled[2]
			&& lpSelection.memoryLevel[1] == 2
			&& lpSelection.memoryLevel[2] == 3);
	rawLatencies[4] = 8;
	levelFits[4] = false;
	CHECK("select levels 2 and 3 when level 4 exceeds maximum",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection)
			&& lpSelection.enabled[0] && lpSelection.enabled[1]
			&& lpSelection.enabled[2]
			&& lpSelection.memoryLevel[1] == 2
			&& lpSelection.memoryLevel[2] == 3);
	levelFits[3] = false;
	CHECK("disable LP3 when its selected level exceeds maximum",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection)
			&& lpSelection.enabled[0] && lpSelection.enabled[1]
			&& !lpSelection.enabled[2]);
	levelFits[1] = false;
	CHECK("disable all LP levels when LP1 exceeds maximum",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection)
			&& !lpSelection.enabled[0] && !lpSelection.enabled[1]
			&& !lpSelection.enabled[2]);
	levelFits[1] = true;
	levelFits[0] = false;
	CHECK("reject unsupported WM_PIPE level",
		!haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection));
	levelFits[0] = true;
	rawLatencies[1] = 64;
	CHECK("disable LP chain when latency field cannot be encoded",
		haswell_select_low_power_watermarks(levelFits, rawLatencies, false,
			lpSelection) && !lpSelection.enabled[0]);
	rawLatencies[1] = 5;

	bool partition12Fits[5] = { true, true, true, true, true };
	bool partition56Fits[5] = { true, true, true, true, true };
	uint32 selectedPartition = 99;
	haswell_watermark_lp_selection selectedLP = {};
	partition12Fits[3] = false;
	partition12Fits[4] = false;
	CHECK("choose partition with deepest enabled LP level",
		haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 1, true, false, false, false, selectedPartition, selectedLP)
			&& selectedPartition == HASWELL_WATERMARK_PARTITION_5_6
			&& haswell_low_power_highest_enabled_level(selectedLP) == 3);
	partition12Fits[3] = true;
	partition12Fits[4] = true;
	CHECK("prefer FBC watermark when LP depth ties",
		haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 1, true, false, false, true, selectedPartition, selectedLP)
			&& selectedPartition == HASWELL_WATERMARK_PARTITION_5_6);
	CHECK("prefer 1:2 partition when LP depth and FBC tie",
		haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 1, true, false, false, false, selectedPartition, selectedLP)
			&& selectedPartition == HASWELL_WATERMARK_PARTITION_1_2);
	CHECK("do not evaluate 5:6 partition with multiple active pipes",
		haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 2, true, false, false, false,
			selectedPartition, selectedLP)
			&& selectedPartition == HASWELL_WATERMARK_PARTITION_1_2);
	CHECK("do not evaluate 5:6 partition without sprites",
		haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 1, false, false, false, false,
			selectedPartition, selectedLP)
			&& selectedPartition == HASWELL_WATERMARK_PARTITION_1_2);
	partition12Fits[0] = false;
	partition56Fits[0] = false;
	CHECK("reject partition candidates with unsupported WM_PIPE",
		!haswell_choose_watermark_partition(partition12Fits, partition56Fits,
			rawLatencies, 1, true, false, false, false, selectedPartition, selectedLP));

	haswell_watermark_maximums maximums = {};
	CHECK("single pipe without sprite uses primary maximum 768",
		haswell_get_watermark_maximums(1, false,
			HASWELL_WATERMARK_PARTITION_1_2, maximums)
			&& maximums.primary == 768 && maximums.sprite == 0
			&& maximums.cursor == 255 && maximums.fbc == 15);
	CHECK("single pipe sprite partition 1:2 maxima",
		haswell_get_watermark_maximums(1, true,
			HASWELL_WATERMARK_PARTITION_1_2, maximums)
			&& maximums.primary == 384 && maximums.sprite == 384);
	CHECK("single pipe sprite partition 5:6 maxima",
		haswell_get_watermark_maximums(1, true,
			HASWELL_WATERMARK_PARTITION_5_6, maximums)
			&& maximums.primary == 128 && maximums.sprite == 640);
	CHECK("multi-pipe sprite maxima",
		haswell_get_watermark_maximums(3, true,
			HASWELL_WATERMARK_PARTITION_1_2, maximums)
			&& maximums.primary == 128 && maximums.sprite == 128
			&& maximums.cursor == 64);
	CHECK("reject invalid active pipe count",
		!haswell_get_watermark_maximums(0, false,
			HASWELL_WATERMARK_PARTITION_1_2, maximums)
		&& !haswell_get_watermark_maximums(4, false,
			HASWELL_WATERMARK_PARTITION_1_2, maximums));
	CHECK("reject invalid partition",
		!haswell_get_watermark_maximums(1, true, 2, maximums));
	CHECK("compare against watermark maximum without clamping",
		haswell_watermark_fits_maximum(127, 127)
			&& !haswell_watermark_fits_maximum(128, 127));

	uint32 adjustedRate = 0;
	CHECK("apply panel fitter downscale adjustment",
		haswell_adjust_watermark_pixel_rate(148500, 1920, 1080, 1700,
			964, false, adjustedRate) == HASWELL_WATERMARK_OK
			&& adjustedRate == 187900);
	CHECK("apply progressive-fetch interlace adjustment",
		haswell_adjust_watermark_pixel_rate(148500, 1920, 1080, 1920,
			1080, true, adjustedRate) == HASWELL_WATERMARK_OK
			&& adjustedRate == 297000);
	CHECK("do not reduce rate for panel fitter upscaling",
		haswell_adjust_watermark_pixel_rate(148500, 1920, 1080, 2000,
			1200, false, adjustedRate) == HASWELL_WATERMARK_OK
			&& adjustedRate == 148500);

	uint32 latencies[5] = {};
	uint64 sskpd = ((uint64)10 << 56) | ((uint64)5 << 32)
		| ((uint64)4 << 20) | ((uint64)3 << 12) | ((uint64)2 << 4) | 7;
	uint32 rawValues[5] = {};
	CHECK("decode raw WM_LP latency register values",
		haswell_decode_watermark_latency_register_values(sskpd, rawValues)
			&& rawValues[0] == 10 && rawValues[1] == 2
			&& rawValues[2] == 3 && rawValues[3] == 4
			&& rawValues[4] == 5);
	CHECK("decode SSKPD latency fields",
		haswell_decode_watermark_latencies(sskpd, latencies)
			&& latencies[0] == 10 && latencies[1] == 10
			&& latencies[2] == 15 && latencies[3] == 20
			&& latencies[4] == 25);
	CHECK("fall back to old WM0 when new WM0 is zero",
		haswell_decode_watermark_latencies((uint64)7, latencies)
			&& latencies[0] == 7);
	CHECK("reject null SSKPD output",
		!haswell_decode_watermark_latencies((uint64)0, NULL));

	// Intel Volume 11b Method 1 example: 108 MHz, 4 Bpp, 7.5 us.
	CHECK("calculate Intel Method 1 example",
		haswell_compute_sprite_watermark(108000, 2200, 1920, 4, 75,
			watermark) == HASWELL_WATERMARK_OK
			&& watermark.method1 == 53);

	uint32 primaryWatermark = 0;
	CHECK("primary WM_PIPE uses Method 1",
		haswell_compute_primary_watermark(108000, 2200, 1920, 4, 75,
			false, primaryWatermark) == HASWELL_WATERMARK_OK
			&& primaryWatermark == 53);
	CHECK("primary WM_LP uses the lesser method",
		haswell_compute_primary_watermark(108000, 2200, 1920, 4, 75,
			true, primaryWatermark) == HASWELL_WATERMARK_OK
			&& primaryWatermark == 53);
	uint32 cursorWatermark = 0;
	CHECK("cursor watermark uses Method 2",
		haswell_compute_cursor_watermark(64000, 800, 640, 4, 17,
			cursorWatermark) == HASWELL_WATERMARK_OK
			&& cursorWatermark == 42);
	uint32 fbcWatermark = 0;
	CHECK("calculate Intel FBC watermark example",
		haswell_compute_fbc_watermark(124, 800, 4, fbcWatermark)
			== HASWELL_WATERMARK_OK && fbcWatermark == 5);

	// Intel Volume 11b Method 2 example: 640 px, 4 Bpp, 12.5 us line,
	// 1.7 us latency. Pixel rate 64 MHz and htotal 800 produce 12.5 us.
	CHECK("calculate Intel Method 2 example",
		haswell_compute_sprite_watermark(64000, 800, 640, 4, 17,
			watermark) == HASWELL_WATERMARK_OK
			&& watermark.method2 == 42);

	CHECK("select lesser sprite method",
		watermark.selected == (watermark.method1 < watermark.method2
			? watermark.method1 : watermark.method2));

	// At 148.5 MHz, 4 Bpp and 25.5 us the Method 1 result exceeds 127.
	CHECK("reject unsupported WM_PIPE watermark without clamping",
		haswell_compute_sprite_watermark(148500, 2200, 1920, 4, 255,
			watermark) == HASWELL_WATERMARK_OK
			&& !haswell_sprite_watermark_fits_pipe(watermark));

	if (sFailures != 0) {
		printf("%ld Haswell watermark test(s) failed\n", (long)sFailures);
		return 1;
	}

	printf("Haswell sprite watermark tests passed\n");
	return 0;
}
