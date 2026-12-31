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


PspV14MmioMailboxReader::PspV14MmioMailboxReader()
	:
	fMmioBase(nullptr),
	fMmioSize(0),
	fC2pmsg35Offset(0),
	fC2pmsg36Offset(0),
	fC2pmsg81Offset(0),
	fInitialized(false)
{
}


bool
PspV14MmioMailboxReader::Initialize(volatile uint8_t* mmioBase,
	size_t mmioSize, uint32_t mp0BaseDwordOffset)
{
	if (mmioBase == nullptr
		|| ((uintptr_t)mmioBase & (sizeof(uint32_t) - 1)) != 0) {
		return false;
	}

	size_t c2pmsg35 = 0;
	size_t c2pmsg36 = 0;
	size_t c2pmsg81 = 0;
	if (!GetPspV14MailboxRegisterByteOffset(mp0BaseDwordOffset,
			PspV14MailboxRegister::C2pmsg35, mmioSize, &c2pmsg35)
		|| !GetPspV14MailboxRegisterByteOffset(mp0BaseDwordOffset,
			PspV14MailboxRegister::C2pmsg36, mmioSize, &c2pmsg36)
		|| !GetPspV14MailboxRegisterByteOffset(mp0BaseDwordOffset,
			PspV14MailboxRegister::C2pmsg81, mmioSize, &c2pmsg81)) {
		return false;
	}

	fMmioBase = mmioBase;
	fMmioSize = mmioSize;
	fC2pmsg35Offset = c2pmsg35;
	fC2pmsg36Offset = c2pmsg36;
	fC2pmsg81Offset = c2pmsg81;
	fInitialized = true;
	return true;
}


void
PspV14MmioMailboxReader::Shutdown()
{
	fMmioBase = nullptr;
	fMmioSize = 0;
	fC2pmsg35Offset = 0;
	fC2pmsg36Offset = 0;
	fC2pmsg81Offset = 0;
	fInitialized = false;
}


bool
PspV14MmioMailboxReader::IsInitialized() const
{
	return fInitialized;
}


PspV14MailboxIo
PspV14MmioMailboxReader::Io()
{
	PspV14MailboxIo io = {};
	if (fInitialized) {
		io.context = this;
		io.readRegister = ReadRegisterCallback;
		// Deliberately leave writeRegister and delayMilliseconds null:
		// this transport is diagnostic/read-only, not a bootloader path.
	}
	return io;
}


bool
PspV14MmioMailboxReader::ReadRegisterCallback(void* context,
	PspV14MailboxRegister reg, uint32_t* value)
{
	return context != nullptr
		&& static_cast<PspV14MmioMailboxReader*>(context)->ReadRegister(reg,
			value);
}


bool
PspV14MmioMailboxReader::ReadRegister(PspV14MailboxRegister reg,
	uint32_t* value) const
{
	if (!fInitialized || fMmioBase == nullptr || value == nullptr)
		return false;

	size_t offset = 0;
	switch (reg) {
		case PspV14MailboxRegister::C2pmsg35:
			offset = fC2pmsg35Offset;
			break;
		case PspV14MailboxRegister::C2pmsg36:
			offset = fC2pmsg36Offset;
			break;
		case PspV14MailboxRegister::C2pmsg81:
			offset = fC2pmsg81Offset;
			break;
		default:
			return false;
	}
	if (offset > fMmioSize
		|| fMmioSize - offset < sizeof(uint32_t)) {
		return false;
	}

	__sync_synchronize();
	const volatile uint32_t* address
		= (const volatile uint32_t*)(fMmioBase + offset);
	const uint32_t result = *address;
	__sync_synchronize();
	*value = result;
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
