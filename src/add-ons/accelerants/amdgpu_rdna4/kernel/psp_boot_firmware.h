/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_BOOT_FIRMWARE_H
#define AMDGPU_RDNA4_PSP_BOOT_FIRMWARE_H

#include "psp_bootloader.h"
#include "psp_firmware.h"

namespace amd::rdna4 {

enum class PspV14SosFirmwareSet : uint8_t {
	Primary,
	Auxiliary
};

// Converts a validated firmware bundle into the exact component slots used
// by the PSP bootloader. The returned byte ranges borrow bundle->sosData;
// the bundle must remain acquired until the bootloader has finished copying
// every selected component into DMA staging memory.
//
// v2.1 selection follows Linux's descriptor-window rules: primary consumes
// [0, count - auxiliaryIndex), auxiliary consumes [auxiliaryIndex, count).
// v1.3 auxiliary selection uses its explicit SYS_DRV_AUX and SOS_AUX records.
// Unsupported set variants fail closed. No MMIO or DMA operation occurs.
PspFirmwareStatus BuildPspV14BootFirmware(
	const PspV14FirmwareBundle* bundle, PspV14SosFirmwareSet firmwareSet,
	PspV14BootFirmware* firmware);

} // namespace amd::rdna4

#endif
