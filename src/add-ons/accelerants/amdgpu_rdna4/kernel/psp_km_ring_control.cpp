/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_km_ring_control.h"

#include "psp_km_ring.h"
#include "psp_platform.h"
#include "psp_device_memory.h"

namespace amd::rdna4 {
namespace {

bool
IsValidIo(const PspV14KmRingControlIo& io)
{
	return io.readRegister != nullptr && io.writeRegister != nullptr
		&& io.delayMilliseconds != nullptr;
}


PspV14KmRingControlStatus
WaitForMask(const PspV14KmRingControlIo& io, PspV14KmRingRegister reg,
	uint32_t mask, uint32_t timeoutMs)
{
	for (uint32_t elapsed = 0; elapsed < timeoutMs; ++elapsed) {
		uint32_t value = 0;
		if (!io.readRegister(io.context, reg, &value))
			return PspV14KmRingControlStatus::IoError;
		if ((value & mask) == mask)
			return PspV14KmRingControlStatus::Ok;
		io.delayMilliseconds(io.context, 1);
	}
	return PspV14KmRingControlStatus::Timeout;
}


bool
MapRingRegister(PspV14KmRingRegister ringRegister,
	PspV14MailboxRegister* mailboxRegister)
{
	if (mailboxRegister == nullptr)
		return false;
	switch (ringRegister) {
		case PspV14KmRingRegister::C2pmsg64:
			*mailboxRegister = PspV14MailboxRegister::C2pmsg64;
			return true;
		case PspV14KmRingRegister::C2pmsg67:
			*mailboxRegister = PspV14MailboxRegister::C2pmsg67;
			return true;
		case PspV14KmRingRegister::C2pmsg69:
			*mailboxRegister = PspV14MailboxRegister::C2pmsg69;
			return true;
		case PspV14KmRingRegister::C2pmsg70:
			*mailboxRegister = PspV14MailboxRegister::C2pmsg70;
			return true;
		case PspV14KmRingRegister::C2pmsg71:
			*mailboxRegister = PspV14MailboxRegister::C2pmsg71;
			return true;
	}
	return false;
}


bool
ReadMailboxRegister(void* context, PspV14KmRingRegister reg, uint32_t* value)
{
	if (context == nullptr || value == nullptr)
		return false;
	auto* mailbox = static_cast<PspV14MailboxIo*>(context);
	PspV14MailboxRegister mailboxRegister;
	return mailbox->readRegister != nullptr
		&& MapRingRegister(reg, &mailboxRegister)
		&& mailbox->readRegister(mailbox->context, mailboxRegister, value);
}


bool
WriteMailboxRegister(void* context, PspV14KmRingRegister reg, uint32_t value)
{
	if (context == nullptr)
		return false;
	auto* mailbox = static_cast<PspV14MailboxIo*>(context);
	PspV14MailboxRegister mailboxRegister;
	return mailbox->writeRegister != nullptr
		&& MapRingRegister(reg, &mailboxRegister)
		&& mailbox->writeRegister(mailbox->context, mailboxRegister, value);
}


void
DelayMailbox(void* context, uint32_t milliseconds)
{
	if (context == nullptr)
		return;
	auto* mailbox = static_cast<PspV14MailboxIo*>(context);
	if (mailbox->delayMilliseconds != nullptr)
		mailbox->delayMilliseconds(mailbox->context, milliseconds);
}


} // namespace


bool
BuildPspV14KmRingControlIo(PspV14MailboxIo* mailbox,
	PspV14KmRingControlIo* io)
{
	if (mailbox == nullptr || io == nullptr
		|| mailbox->readRegister == nullptr
		|| mailbox->writeRegister == nullptr
		|| mailbox->delayMilliseconds == nullptr) {
		return false;
	}
	io->context = mailbox;
	io->readRegister = ReadMailboxRegister;
	io->writeRegister = WriteMailboxRegister;
	io->delayMilliseconds = DelayMailbox;
	return true;
}


PspV14KmRingControlStatus
CreatePspV14KmRing(uint64_t ringMcAddress, uint32_t ringSizeBytes,
	uint32_t timeoutMs, const PspV14KmRingControlIo& io)
{
	if (!IsValidIo(io) || timeoutMs == 0)
		return PspV14KmRingControlStatus::InvalidArgument;
	if (ringSizeBytes != kPspV14KmRingSize)
		return PspV14KmRingControlStatus::InvalidSize;
	// A 4 KiB-aligned base plus a 4 KiB ring always fits in uint64_t,
	// including the highest representable aligned base address.
	if (ringMcAddress == 0 || (ringMcAddress & 0xfff) != 0)
		return PspV14KmRingControlStatus::InvalidAddress;

	PspV14KmRingControlStatus status = WaitForMask(io,
		PspV14KmRingRegister::C2pmsg64, kPspV14KmRingReadyMask, timeoutMs);
	if (status != PspV14KmRingControlStatus::Ok)
		return status;

	if (!io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg69,
			static_cast<uint32_t>(ringMcAddress))
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg70,
			static_cast<uint32_t>(ringMcAddress >> 32))
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg71,
			ringSizeBytes)
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg64,
			kPspV14KmRingCreateCommand)) {
		return PspV14KmRingControlStatus::IoError;
	}

	// Linux PSP 14 inserts a 20 ms delay before checking the response flag.
	io.delayMilliseconds(io.context, 20);
	return WaitForMask(io, PspV14KmRingRegister::C2pmsg64,
		kPspV14KmRingReadyMask, timeoutMs);
}


PspV14KmRingControlStatus
DestroyPspV14KmRing(uint32_t timeoutMs,
	const PspV14KmRingControlIo& io)
{
	if (!IsValidIo(io) || timeoutMs == 0)
		return PspV14KmRingControlStatus::InvalidArgument;
	if (!io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg64,
			kPspV14KmRingDestroyCommand)) {
		return PspV14KmRingControlStatus::IoError;
	}
	io.delayMilliseconds(io.context, 20);
	return WaitForMask(io, PspV14KmRingRegister::C2pmsg64,
		kPspV14KmRingReadyMask, timeoutMs);
}



PspV14KmRingControlStatus
CreatePspV14KmRing(PspV14DeviceMemory* ringMemory, uint32_t timeoutMs,
	const PspV14KmRingControlIo& io)
{
	if (ringMemory == nullptr || !ringMemory->acquired)
		return PspV14KmRingControlStatus::InvalidArgument;
	if (ringMemory->allocation.size < kPspV14KmRingSize)
		return PspV14KmRingControlStatus::InvalidSize;
	if (ringMemory->allocation.domain != PspV14MemoryDomain::Vram
		&& ringMemory->allocation.domain != PspV14MemoryDomain::Gtt) {
		return PspV14KmRingControlStatus::InvalidAddress;
	}

	uint64_t ringMcAddress = 0;
	if (GetPspV14DeviceMemoryAddress(ringMemory, 0, kPspV14KmRingSize,
			&ringMcAddress) != PspV14DeviceMemoryStatus::Ok) {
		return PspV14KmRingControlStatus::InvalidAddress;
	}
	if (SyncPspV14DeviceMemoryForDevice(ringMemory, 0,
			kPspV14KmRingSize) != PspV14DeviceMemoryStatus::Ok) {
		return PspV14KmRingControlStatus::IoError;
	}
	return CreatePspV14KmRing(ringMcAddress, kPspV14KmRingSize,
		timeoutMs, io);
}


PspV14KmRingControlStatus
DestroyPspV14KmRing(PspV14DeviceMemory* ringMemory, uint32_t timeoutMs,
	const PspV14KmRingControlIo& io)
{
	if (ringMemory == nullptr || !ringMemory->acquired)
		return PspV14KmRingControlStatus::InvalidArgument;
	PspV14KmRingControlStatus status = DestroyPspV14KmRing(timeoutMs, io);
	if (status == PspV14KmRingControlStatus::Ok
		&& ReleasePspV14DeviceMemory(ringMemory)
			!= PspV14DeviceMemoryStatus::Ok) {
		return PspV14KmRingControlStatus::IoError;
	}
	return status;
}

PspV14KmRingControlStatus
ReadPspV14KmRingWritePointer(const PspV14KmRingControlIo& io,
	uint32_t* writePointerDwords)
{
	if (io.readRegister == nullptr || writePointerDwords == nullptr)
		return PspV14KmRingControlStatus::InvalidArgument;
	uint32_t value = 0;
	if (!io.readRegister(io.context, PspV14KmRingRegister::C2pmsg67,
			&value)) {
		return PspV14KmRingControlStatus::IoError;
	}
	*writePointerDwords = value;
	return PspV14KmRingControlStatus::Ok;
}


PspV14KmRingControlStatus
WritePspV14KmRingWritePointer(const PspV14KmRingControlIo& io,
	uint32_t writePointerDwords, uint32_t ringSizeBytes)
{
	if (io.writeRegister == nullptr)
		return PspV14KmRingControlStatus::InvalidArgument;
	size_t offset = 0;
	uint32_t next = 0;
	if (GetPspV14KmRingFrameOffset(writePointerDwords, ringSizeBytes,
			&offset, &next) != PspV14KmRingStatus::Ok) {
		return PspV14KmRingControlStatus::InvalidArgument;
	}
	(void)offset;
	(void)next;
	return io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg67,
		writePointerDwords) ? PspV14KmRingControlStatus::Ok
		: PspV14KmRingControlStatus::IoError;
}

} // namespace amd::rdna4
