/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_PROVIDER_H
#define HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_PROVIDER_H

#include "psp_firmware.h"

namespace amdgpu_rdna4 {

// Kernel-owned provider. It accepts only standard PSP 14.0.2/14.0.3 names
// produced by SelectPspV14FirmwareNames(); kicker and caller-chosen paths are
// deliberately rejected. Returned blobs remain owned until release().
amd::rdna4::PspV14FirmwareProvider CreateHaikuPspV14FirmwareProvider();

bool IsHaikuPspV14FirmwarePathAllowed(const char* path);

} // namespace amdgpu_rdna4

#endif
