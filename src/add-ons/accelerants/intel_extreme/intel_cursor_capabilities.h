/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Generation-specific legacy Intel cursor constraints cross-checked against
 * Linux i915. This is validation metadata only; it does not enable a runtime
 * cursor path.
 */

#ifndef INTEL_CURSOR_CAPABILITIES_H
#define INTEL_CURSOR_CAPABILITIES_H

#include <stdint.h>


enum intel_legacy_cursor_platform {
	INTEL_CURSOR_PLATFORM_I830,
	INTEL_CURSOR_PLATFORM_I85X,
	INTEL_CURSOR_PLATFORM_I915_I945,
	INTEL_CURSOR_PLATFORM_I845_I865,
	INTEL_CURSOR_PLATFORM_G4X,
	INTEL_CURSOR_PLATFORM_GEN5_GEN6
};


struct intel_legacy_cursor_capabilities {
	uint32_t minimumPhysicalAlignment;
	uint32_t maximumStride;
	bool usesArgb32;
	bool hasStrideField;
	bool hasIndependentHeight;
	bool requiresPipeSelect;
	bool usesPipeLocalRegisters;
};


static inline bool
intel_legacy_cursor_capabilities_for_platform(
	enum intel_legacy_cursor_platform platform, bool vt-dWorkaround,
	intel_legacy_cursor_capabilities& capabilities)
{
	intel_legacy_cursor_capabilities result = {};
	result.usesArgb32 = true;

	switch (platform) {
		case INTEL_CURSOR_PLATFORM_I830:
			// Almador erratum: 32bpp cursor surface is 16 KiB aligned.
			result.minimumPhysicalAlignment = 16 * 1024;
			result.maximumStride = 256 * 4;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I85X:
			result.minimumPhysicalAlignment = 256;
			result.maximumStride = 256 * 4;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I915_I945:
			result.minimumPhysicalAlignment = vt-dWorkaround
				? 64 * 1024 : 4 * 1024;
			result.maximumStride = 256 * 4;
			result.requiresPipeSelect = true;
			break;

		case INTEL_CURSOR_PLATFORM_I845_I865:
			result.minimumPhysicalAlignment = 32;
			result.maximumStride = 2048;
			result.hasStrideField = true;
			result.hasIndependentHeight = true;
			break;

		case INTEL_CURSOR_PLATFORM_G4X:
		case INTEL_CURSOR_PLATFORM_GEN5_GEN6:
			result.minimumPhysicalAlignment = vt-dWorkaround
				? 64 * 1024 : 4 * 1024;
			result.maximumStride = 256 * 4;
			result.usesPipeLocalRegisters = true;
			break;

		default:
			return false;
	}

	capabilities = result;
	return true;
}


static inline bool
intel_legacy_cursor_stride_valid(
	const intel_legacy_cursor_capabilities& capabilities,
	uint32_t width, uint32_t stride)
{
	if (width == 0 || stride == 0 || stride > capabilities.maximumStride
		|| width > capabilities.maximumStride / 4 || stride < width * 4)
		return false;

	if (capabilities.hasStrideField) {
		return stride == 256 || stride == 512 || stride == 1024
			|| stride == 2048;
	}

	return stride == width * 4;
}


static inline bool
intel_legacy_cursor_dimensions_valid(
	const intel_legacy_cursor_capabilities& capabilities,
	uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
		return false;

	if (capabilities.hasIndependentHeight)
		return width <= capabilities.maximumStride / 4
			&& (width & 63) == 0;

	if (width != 64 && width != 128 && width != 256)
		return false;

	return height == width;
}


#endif // INTEL_CURSOR_CAPABILITIES_H
