/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_bootloader.h"

namespace amd::rdna4 {
namespace {

struct Stage {
	const PspV14FirmwareComponent* component;
	uint32_t command;
};

bool
IsPresent(const PspV14FirmwareComponent& component)
{
	return component.data != nullptr && component.size != 0;
}

PspV14BootStatus
LoadComponent(const PspV14FirmwareComponent& component, uint32_t command,
	uint64_t stagingGpuAddress, uint32_t timeoutMs,
	const PspV14BootloaderOps& ops)
{
	uint32_t sosValue = 0;
	if (!ops.readSosSignOfLife(ops.context, &sosValue))
		return PspV14BootStatus::IoError;
	if (sosValue != 0)
		return PspV14BootStatus::AlreadyRunning;

	if (!ops.waitForBootloaderReady(ops.context, timeoutMs))
		return PspV14BootStatus::Timeout;
	if (!ops.clearStagingBuffer(ops.context)
		|| !ops.copyToStagingBuffer(ops.context, component.data, component.size)
		|| !ops.syncStagingBufferForDevice(ops.context)) {
		return PspV14BootStatus::IoError;
	}
	if (!ops.writeC2pmsg36(ops.context,
		static_cast<uint32_t>(stagingGpuAddress >> 20))) {
		return PspV14BootStatus::IoError;
	}
	if (!ops.writeC2pmsg35(ops.context, command))
		return PspV14BootStatus::RecoveryRequired;
	// Once the command write is attempted, hardware may have consumed it even
	// if the transport reports an error. Do not allow a blind retry.
	if (!ops.waitForBootloaderReady(ops.context, timeoutMs))
		return PspV14BootStatus::RecoveryRequired;
	return PspV14BootStatus::Ok;
}

} // namespace


static PspV14BootStatus
RunPspV14BootloaderLocked(const PspV14BootFirmware& firmware,
	uint64_t stagingGpuAddress, uint32_t timeoutMs,
	const PspV14BootloaderOps& ops)
{
	if (ops.readSosSignOfLife == nullptr
		|| ops.waitForBootloaderReady == nullptr
		|| ops.clearStagingBuffer == nullptr
		|| ops.copyToStagingBuffer == nullptr
		|| ops.syncStagingBufferForDevice == nullptr
		|| ops.writeC2pmsg36 == nullptr || ops.writeC2pmsg35 == nullptr
		|| ops.delayMilliseconds == nullptr
		|| ops.waitForSosSignOfLifeChange == nullptr || timeoutMs == 0
		|| timeoutMs > kPspV14MaximumBootTimeoutMs) {
		return PspV14BootStatus::InvalidArgument;
	}
	if ((stagingGpuAddress & (kPspV14StagingBufferSize - 1)) != 0
		|| (stagingGpuAddress >> 20) > 0xffffffffULL) {
		return PspV14BootStatus::InvalidStagingAddress;
	}

	// Preflight every supplied image before the first mailbox operation so a
	// malformed late-stage image cannot leave the PSP partially initialized.
	const PspV14FirmwareComponent* components[] = {
		&firmware.keyDatabase, &firmware.splTable, &firmware.sysDriver,
		&firmware.socDriver, &firmware.interfaceDriver,
		&firmware.hardwareAuthDriver, &firmware.rasDriver,
		&firmware.ipKeyManagerDriver, &firmware.secureOs
	};
	for (const PspV14FirmwareComponent* component : components) {
		if ((component->data == nullptr) != (component->size == 0)
			|| (component->size > kPspV14StagingBufferSize)) {
			return PspV14BootStatus::InvalidFirmwareSize;
		}
	}
	if (!IsPresent(firmware.sysDriver) || !IsPresent(firmware.secureOs))
		return PspV14BootStatus::InvalidFirmwareSize;

	uint32_t sosValue = 0;
	if (!ops.readSosSignOfLife(ops.context, &sosValue))
		return PspV14BootStatus::IoError;
	if (sosValue != 0)
		return PspV14BootStatus::AlreadyRunning;

	const Stage stages[] = {
		{&firmware.keyDatabase, kPspV14LoadKeyDatabase},
		{&firmware.splTable, kPspV14LoadSplTable},
		{&firmware.sysDriver, kPspV14LoadSysDriver},
		{&firmware.socDriver, kPspV14LoadSocDriver},
		{&firmware.interfaceDriver, kPspV14LoadInterfaceDriver},
		{&firmware.hardwareAuthDriver, kPspV14LoadHardwareAuthDriver},
		{&firmware.rasDriver, kPspV14LoadRasDriver},
		{&firmware.ipKeyManagerDriver, kPspV14LoadIpKeyManagerDriver}
	};

	for (const Stage& stage : stages) {
		const PspV14FirmwareComponent& component = *stage.component;
		if (!IsPresent(component)) {
			if (component.data != nullptr || component.size != 0)
				return PspV14BootStatus::InvalidFirmwareSize;
			continue;
		}
		if (component.size > kPspV14StagingBufferSize)
			return PspV14BootStatus::InvalidFirmwareSize;
		PspV14BootStatus status = LoadComponent(component, stage.command,
			stagingGpuAddress, timeoutMs, ops);
		if (status == PspV14BootStatus::AlreadyRunning)
			return PspV14BootStatus::AlreadyRunning;
		if (status != PspV14BootStatus::Ok)
			return status;
	}

	if (!IsPresent(firmware.secureOs))
		return PspV14BootStatus::InvalidFirmwareSize;
	if (firmware.secureOs.size > kPspV14StagingBufferSize)
		return PspV14BootStatus::InvalidFirmwareSize;

	if (!ops.readSosSignOfLife(ops.context, &sosValue))
		return PspV14BootStatus::IoError;
	if (sosValue != 0)
		return PspV14BootStatus::AlreadyRunning;
	if (!ops.waitForBootloaderReady(ops.context, timeoutMs))
		return PspV14BootStatus::Timeout;
	if (!ops.clearStagingBuffer(ops.context)
		|| !ops.copyToStagingBuffer(ops.context, firmware.secureOs.data,
			firmware.secureOs.size)
		|| !ops.syncStagingBufferForDevice(ops.context)) {
		return PspV14BootStatus::IoError;
	}
	if (!ops.writeC2pmsg36(ops.context,
		static_cast<uint32_t>(stagingGpuAddress >> 20))) {
		return PspV14BootStatus::IoError;
	}
	if (!ops.writeC2pmsg35(ops.context, kPspV14LoadSecureOs))
		return PspV14BootStatus::RecoveryRequired;

	// Linux inserts this delay before waiting for the sOS sign-of-life change.
	ops.delayMilliseconds(ops.context, 20);
	if (!ops.waitForSosSignOfLifeChange(ops.context, sosValue, timeoutMs))
		return PspV14BootStatus::RecoveryRequired;
	return PspV14BootStatus::Ok;
}

PspV14BootStatus
RunPspV14Bootloader(const PspV14BootFirmware& firmware,
	uint64_t stagingGpuAddress, uint32_t timeoutMs,
	const PspV14BootloaderOps& ops)
{
	if (ops.lockMailbox == nullptr || ops.unlockMailbox == nullptr)
		return PspV14BootStatus::InvalidArgument;
	if (!ops.lockMailbox(ops.context))
		return PspV14BootStatus::IoError;
	PspV14BootStatus status = RunPspV14BootloaderLocked(firmware,
		stagingGpuAddress, timeoutMs, ops);
	ops.unlockMailbox(ops.context);
	return status;
}


} // namespace amd::rdna4
