/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */

#include <stdio.h>
#include <SupportDefs.h>

#include "intel_gen8plus_scanout_validation.h"

#define CHECK(x) do { if (!(x)) { \
	fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #x); \
	return 1; \
} } while (0)

int
main()
{
	const uint32 enabled = 1u << 31;
	const uint32 tiled = 7u << 10;
	const uint32 formatMask = 0xfu << 24;
	const uint32 format32 = 4u << 24;
	const uint32 surface = 0x200000;
	const uint32 pitch = 4096;
	const uint32 offset = (3u << 16) | 5u;
	const uint32 size = (479u << 16) | 639u;
	intel_gen8plus_scanout_plane planes[3] = {};
	planes[0].control = enabled | format32;
	planes[0].surface = surface;
	planes[0].stride = pitch / 64;
	planes[0].offset = offset;
	planes[0].size = size;
	planes[0].position = 0;

	CHECK(intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	// An inactive secondary pipe is permitted.
	CHECK(planes[1].control == 0 && planes[2].control == 0);

	// Reject tiled, rotated, wrong-format, wrong-base, wrong-stride and
	// wrong-offset surfaces rather than enabling CPU writes to them.
	planes[0].control |= 1u << 10;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].control &= ~tiled;
	planes[0].control |= 1;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].control &= ~3u;
	planes[0].control = enabled | (5u << 24);
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].control = enabled | format32;
	planes[0].surface += 4096;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].surface = surface;
	planes[0].stride++;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].stride = pitch / 64;
	planes[0].offset++;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	planes[0].offset = offset;
	planes[0].size++;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].size = size;
	planes[0].position = 1;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));
	planes[0].position = 0;

	// The first byte may be inside the surface while the fetched row extends
	// beyond pitch after applying the source X offset.
	planes[0].offset = (3u << 16) | 900u;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, planes[0].offset, size, 0,
		4, (uint64)pitch * 1080, pitch));
	planes[0].offset = (700u << 16) | 5u;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, planes[0].offset, size, 0,
		4, (uint64)pitch * 1080, pitch));
	planes[0].offset = offset;

	// Every active primary plane must use the same validated surface.
	planes[0].offset = offset;
	planes[1].control = enabled | format32;
	planes[1].surface = surface + 4096;
	planes[1].stride = pitch / 64;
	planes[1].offset = offset;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	// Broadwell Gen8 stores its stride in 64-byte units and retains the
	// legacy primary-plane format field.
	planes[1].control = 0;
	planes[2].control = 0;
	planes[0].control = enabled | (6u << 26);
	planes[0].surface = surface;
	planes[0].stride = pitch / 64;
	planes[0].offset = offset;
	planes[0].size = size;
	planes[0].position = 0;
	CHECK(intel_gen8plus_scanout_is_valid(planes, 3, enabled, 7u << 10, 3,
		0xfu << 26, 6u << 26, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	// Ice Lake Gen11 expands the format field to include bit 23. The common
	planes[1].control = 0;
	planes[2].control = 0;
	// RGB8888 encoding remains 4 << 24 with the extension bit clear.
	planes[0].control = enabled | format32;
	planes[0].stride = pitch / 64;
	planes[0].size = size;
	planes[0].position = 0;
	CHECK(intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		0x1fu << 23, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	// A display with no active primary plane is not a writable scanout.
	planes[0].control = 0;
	planes[1].control = 0;
	CHECK(!intel_gen8plus_scanout_is_valid(planes, 3, enabled, tiled, 3,
		formatMask, format32, surface, pitch / 64, offset, size, 0, 4,
		(uint64)pitch * 1080, pitch));

	printf("Gen8+ linear scanout tests passed\n");
	return 0;
}
