/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_BOOTLOADER_H
#define AMDGPU_RDNA4_PSP_BOOTLOADER_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

constexpr uint32_t kPspV14StagingBufferSize = 0x100000;
constexpr uint32_t kPspV14C2pmsg35Ready = 0x80000000;
// Keep all polling loops bounded even if a caller supplies an unreasonable timeout.
constexpr uint32_t kPspV14MaximumBootTimeoutMs = 30000;
constexpr uint32_t kPspV14LoadSysDriver = 0x00010000;
constexpr uint32_t kPspV14LoadSecureOs = 0x00020000;
constexpr uint32_t kPspV14LoadKeyDatabase = 0x00080000;
constexpr uint32_t kPspV14LoadSocDriver = 0x000b0000;
constexpr uint32_t kPspV14LoadHardwareAuthDriver = 0x000c0000;
constexpr uint32_t kPspV14LoadInterfaceDriver = 0x000d0000;
constexpr uint32_t kPspV14LoadRasDriver = 0x000e0000;
constexpr uint32_t kPspV14LoadIpKeyManagerDriver = 0x000f0000;
constexpr uint32_t kPspV14LoadSplTable = 0x10000000;

struct PspV14FirmwareComponent {
	const uint8_t* data;
	uint32_t size;
};

struct PspV14BootFirmware {
	PspV14FirmwareComponent keyDatabase;
	PspV14FirmwareComponent splTable;
	PspV14FirmwareComponent sysDriver;
	PspV14FirmwareComponent socDriver;
	PspV14FirmwareComponent interfaceDriver;
	PspV14FirmwareComponent hardwareAuthDriver;
	PspV14FirmwareComponent rasDriver;
	PspV14FirmwareComponent ipKeyManagerDriver;
	PspV14FirmwareComponent secureOs;
};

struct PspV14BootloaderOps {
	void* context;
	bool (*readSosSignOfLife)(void* context, uint32_t* value);
	bool (*waitForBootloaderReady)(void* context, uint32_t timeoutMs);
	bool (*clearStagingBuffer)(void* context);
	bool (*copyToStagingBuffer)(void* context, const uint8_t* data,
		uint32_t size);
	// Make CPU writes visible to the PSP before the mailbox doorbell. The
	// platform implementation must perform the required DMA/cache sync.
	bool (*syncStagingBufferForDevice)(void* context);
	bool (*writeC2pmsg36)(void* context, uint32_t addressInMiB);
	bool (*writeC2pmsg35)(void* context, uint32_t command);
	void (*delayMilliseconds)(void* context, uint32_t milliseconds);
	bool (*waitForSosSignOfLifeChange)(void* context, uint32_t previousValue,
		uint32_t timeoutMs);
	// Serialize the complete firmware-load transaction against other PSP
	// mailbox clients. Both callbacks are mandatory for real hardware.
	bool (*lockMailbox)(void* context);
	void (*unlockMailbox)(void* context);
};

enum class PspV14BootStatus {
	Ok,
	AlreadyRunning,
	InvalidArgument,
	InvalidStagingAddress,
	InvalidFirmwareSize,
	IoError,
	Timeout,
	// A mailbox command may have reached PSP; caller must recover/reset before retry.
	RecoveryRequired
};

// Runs the upstream PSP 14.x bootloader ordering through injected operations.
// The caller owns the DMA staging buffer and must ensure the supplied DMA
// address is 1 MiB aligned and the buffer is at least
// kPspV14StagingBufferSize bytes. The address is the PCI DMA/bus address
// written to C2PMSG36, not a GPU virtual address. The clear
// callback must zero the entire 1 MiB staging area before each component copy.
PspV14BootStatus ValidatePspV14BootFirmware(const PspV14BootFirmware& firmware,\n\tuint64_t stagingDmaAddress, uint32_t timeoutMs);\n\nPspV14BootStatus RunPspV14Bootloader(const PspV14BootFirmware& firmware,
	uint64_t stagingDmaAddress, uint32_t timeoutMs,
	const PspV14BootloaderOps& ops);

} // namespace amd::rdna4

#endif
