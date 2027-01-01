/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_PROVIDER_H
#define HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_PROVIDER_H

#include "psp_firmware.h"

#include <string.h>

namespace amdgpu_rdna4 {

// Kernel-owned provider. It accepts only standard PSP 14.0.2/14.0.3 names
// produced by SelectPspV14FirmwareNames(); kicker and caller-chosen paths are
// deliberately rejected. Returned blobs remain owned until release().
amd::rdna4::PspV14FirmwareProvider CreateHaikuPspV14FirmwareProvider();

inline bool
IsHaikuPspV14FirmwarePathAllowed(const char* path)
{
	if (path == NULL)
		return false;
	static const char* const kAllowedPaths[] = {
		"amdgpu/psp_14_0_2_sos.bin",
		"amdgpu/psp_14_0_2_ta.bin",
		"amdgpu/psp_14_0_3_sos.bin",
		"amdgpu/psp_14_0_3_ta.bin"
	};
	for (size_t i = 0; i < sizeof(kAllowedPaths) / sizeof(kAllowedPaths[0]);
			++i) {
		if (strcmp(path, kAllowedPaths[i]) == 0)
			return true;
	}
	return false;
}

} // namespace amdgpu_rdna4

#endif
