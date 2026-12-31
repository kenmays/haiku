/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_platform.h"

namespace amd::rdna4 {
namespace {

bool
ClearStaging(void* context)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr && platform->clearStagingBuffer(
		platform->stagingContext);
}

bool
CopyStaging(void* context, const uint8_t* data, uint32_t size)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr && platform->copyToStagingBuffer(
		platform->stagingContext, data, size);
}

bool
SyncStaging(void* context)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr && platform->syncStagingBufferForDevice(
		platform->stagingContext);
}

bool
ReadSosSignOfLife(void* context, uint32_t* value)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr && value != nullptr
		&& platform->mailbox.readRegister(platform->mailbox.context,
			PspV14MailboxRegister::C2pmsg81, value);
}

bool
WaitForBootloaderReady(void* context, uint32_t timeoutMs)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	if (platform == nullptr || timeoutMs == 0)
		return false;
	for (uint32_t elapsed = 0; elapsed < timeoutMs; ++elapsed) {
		uint32_t value = 0;
		if (!platform->mailbox.readRegister(platform->mailbox.context,
				PspV14MailboxRegister::C2pmsg35, &value))
			return false;
		if ((value & kPspV14C2pmsg35Ready) != 0)
			return true;
		platform->mailbox.delayMilliseconds(platform->mailbox.context, 1);
	}
	return false;
}

bool
WriteC2pmsg36(void* context, uint32_t value)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr
		&& platform->mailbox.writeRegister(platform->mailbox.context,
			PspV14MailboxRegister::C2pmsg36, value);
}

bool
WriteC2pmsg35(void* context, uint32_t value)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	return platform != nullptr
		&& platform->mailbox.writeRegister(platform->mailbox.context,
			PspV14MailboxRegister::C2pmsg35, value);
}

void
DelayMilliseconds(void* context, uint32_t milliseconds)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	if (platform != nullptr)
		platform->mailbox.delayMilliseconds(platform->mailbox.context,
			milliseconds);
}

bool
WaitForSosSignOfLifeChange(void* context, uint32_t previousValue,
	uint32_t timeoutMs)
{
	auto* platform = static_cast<PspV14PlatformContext*>(context);
	if (platform == nullptr || timeoutMs == 0)
		return false;
	for (uint32_t elapsed = 0; elapsed < timeoutMs; ++elapsed) {
		uint32_t value = 0;
		if (!platform->mailbox.readRegister(platform->mailbox.context,
				PspV14MailboxRegister::C2pmsg81, &value))
			return false;
		if (value != previousValue)
			return true;
		platform->mailbox.delayMilliseconds(platform->mailbox.context, 1);
	}
	return false;
}

} // namespace


bool
GetPspV14MailboxRegisterByteOffset(uint32_t mp0BaseDwordOffset,
	PspV14MailboxRegister reg, size_t mmioSize, size_t* byteOffset)
{
	if (byteOffset == nullptr || mmioSize < sizeof(uint32_t))
		return false;

	uint32_t registerIndex = 0;
	switch (reg) {
		case PspV14MailboxRegister::C2pmsg35:
			registerIndex = 0x0063;
			break;
		case PspV14MailboxRegister::C2pmsg36:
			registerIndex = 0x0064;
			break;
		case PspV14MailboxRegister::C2pmsg81:
			registerIndex = 0x0091;
			break;
		default:
			return false;
	}

	const uint64_t dwordOffset = (uint64_t)mp0BaseDwordOffset
		+ registerIndex;
	if (dwordOffset > UINT32_MAX)
		return false;

	const uint64_t offset = dwordOffset * sizeof(uint32_t);
	if (offset > (uint64_t)mmioSize
		|| (uint64_t)mmioSize - offset < sizeof(uint32_t)
		|| offset > SIZE_MAX) {
		return false;
	}

	*byteOffset = (size_t)offset;
	return true;
}


bool
ReadPspV14MailboxSnapshot(const PspV14MailboxIo& mailbox,
	PspV14MailboxSnapshot* snapshot)
{
	if (snapshot == nullptr || mailbox.readRegister == nullptr)
		return false;
	PspV14MailboxSnapshot result{};
	if (!mailbox.readRegister(mailbox.context,
			PspV14MailboxRegister::C2pmsg35, &result.c2pmsg35)
		|| !mailbox.readRegister(mailbox.context,
			PspV14MailboxRegister::C2pmsg81, &result.c2pmsg81)) {
		return false;
	}
	result.bootloaderReady = (result.c2pmsg35 & kPspV14C2pmsg35Ready) != 0;
	result.secureOsAlive = result.c2pmsg81 != 0;
	*snapshot = result;
	return true;
}


bool
BuildPspV14BootloaderOps(PspV14PlatformContext* context,
	PspV14BootloaderOps* ops)
{
	if (context == nullptr || ops == nullptr || context->stagingContext == nullptr
		|| context->clearStagingBuffer == nullptr
		|| context->copyToStagingBuffer == nullptr
		|| context->syncStagingBufferForDevice == nullptr
		|| context->mailbox.readRegister == nullptr
		|| context->mailbox.writeRegister == nullptr
		|| context->mailbox.delayMilliseconds == nullptr) {
		return false;
	}

	ops->context = context;
	ops->readSosSignOfLife = ReadSosSignOfLife;
	ops->waitForBootloaderReady = WaitForBootloaderReady;
	ops->clearStagingBuffer = ClearStaging;
	ops->copyToStagingBuffer = CopyStaging;
	ops->syncStagingBufferForDevice = SyncStaging;
	ops->writeC2pmsg36 = WriteC2pmsg36;
	ops->writeC2pmsg35 = WriteC2pmsg35;
	ops->delayMilliseconds = DelayMilliseconds;
	ops->waitForSosSignOfLifeChange = WaitForSosSignOfLifeChange;
	return true;
}

} // namespace amd::rdna4
