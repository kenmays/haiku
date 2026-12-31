/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */
#include "haiku_psp_mailbox.h"

namespace amdgpu_rdna4 {

using amd::rdna4::PspV14MailboxRegister;
using amd::rdna4::PspV14MailboxIo;

namespace {

const PspV14MailboxRegister kRegisters[] = {
	PspV14MailboxRegister::C2pmsg35,
	PspV14MailboxRegister::C2pmsg36,
	PspV14MailboxRegister::C2pmsg64,
	PspV14MailboxRegister::C2pmsg67,
	PspV14MailboxRegister::C2pmsg69,
	PspV14MailboxRegister::C2pmsg70,
	PspV14MailboxRegister::C2pmsg71,
	PspV14MailboxRegister::C2pmsg81
};

} // anonymous namespace


HaikuPspMailboxTransport::HaikuPspMailboxTransport()
	:
	fLock(B_BAD_SEM_ID),
	fMmioBase(nullptr),
	fMmioSize(0),
	fOffsets{},
	fInitialized(false)
{
}


HaikuPspMailboxTransport::~HaikuPspMailboxTransport()
{
	(void)Shutdown();
}


bool
HaikuPspMailboxTransport::Initialize(volatile uint8_t* mmioBase,
	size_t mmioSize, uint32_t mp0BaseDwordOffset)
{
	if (fInitialized || mmioBase == nullptr
		|| ((uintptr_t)mmioBase & (sizeof(uint32_t) - 1)) != 0) {
		return false;
	}

	size_t offsets[8] = {};
	for (size_t i = 0; i < 8; ++i) {
		if (!amd::rdna4::GetPspV14MailboxRegisterByteOffset(
				mp0BaseDwordOffset, kRegisters[i], mmioSize, &offsets[i])) {
			return false;
		}
	}

	sem_id lock = create_sem(1, "amdgpu_rdna4 PSP mailbox");
	if (lock < B_OK)
		return false;

	fLock = lock;
	fMmioBase = mmioBase;
	fMmioSize = mmioSize;
	for (size_t i = 0; i < 8; ++i)
		fOffsets[i] = offsets[i];
	fInitialized = true;
	return true;
}


status_t
HaikuPspMailboxTransport::Shutdown()
{
	// The device owner must stop new mailbox clients before teardown.
	// Wait for any transaction already in progress before deleting the lock.
	if (fLock >= B_OK) {
		if (acquire_sem(fLock) != B_OK)
			return B_ERROR;
		release_sem(fLock);
		status_t status = delete_sem(fLock);
		if (status != B_OK)
			return status;
	}
	fLock = B_BAD_SEM_ID;
	fMmioBase = nullptr;
	fMmioSize = 0;
	for (size_t i = 0; i < 8; ++i)
		fOffsets[i] = 0;
	fInitialized = false;
	return B_OK;
}


bool
HaikuPspMailboxTransport::IsInitialized() const
{
	return fInitialized && fLock >= B_OK && fMmioBase != nullptr;
}


PspV14MailboxIo
HaikuPspMailboxTransport::Io()
{
	PspV14MailboxIo io = {};
	if (IsInitialized()) {
		io.context = this;
		io.readRegister = ReadCallback;
		io.writeRegister = WriteCallback;
		io.delayMilliseconds = DelayCallback;
		io.lock = LockCallback;
		io.unlock = UnlockCallback;
	}
	return io;
}


bool
HaikuPspMailboxTransport::ReadCallback(void* context,
	PspV14MailboxRegister reg, uint32_t* value)
{
	return context != nullptr
		&& static_cast<HaikuPspMailboxTransport*>(context)->ReadRegister(
			reg, value);
}


bool
HaikuPspMailboxTransport::WriteCallback(void* context,
	PspV14MailboxRegister reg, uint32_t value)
{
	return context != nullptr
		&& static_cast<HaikuPspMailboxTransport*>(context)->WriteRegister(
			reg, value);
}


void
HaikuPspMailboxTransport::DelayCallback(void*, uint32_t milliseconds)
{
	if (milliseconds == 0)
		return;
	snooze(static_cast<bigtime_t>(milliseconds) * 1000);
}


bool
HaikuPspMailboxTransport::LockCallback(void* context)
{
	auto* transport = static_cast<HaikuPspMailboxTransport*>(context);
	return transport != nullptr && transport->IsInitialized()
		&& acquire_sem(transport->fLock) == B_OK;
}


void
HaikuPspMailboxTransport::UnlockCallback(void* context)
{
	auto* transport = static_cast<HaikuPspMailboxTransport*>(context);
	if (transport != nullptr && transport->fLock >= B_OK)
		release_sem(transport->fLock);
}


size_t
HaikuPspMailboxTransport::OffsetFor(PspV14MailboxRegister reg) const
{
	for (size_t i = 0; i < 8; ++i) {
		if (kRegisters[i] == reg)
			return fOffsets[i];
	}
	return SIZE_MAX;
}


bool
HaikuPspMailboxTransport::ReadRegister(PspV14MailboxRegister reg,
	uint32_t* value) const
{
	if (!IsInitialized() || value == nullptr)
		return false;
	const size_t offset = OffsetFor(reg);
	if (offset == SIZE_MAX || offset > fMmioSize
		|| fMmioSize - offset < sizeof(uint32_t)) {
		return false;
	}

	__sync_synchronize();
	const volatile uint32_t* address
		= reinterpret_cast<const volatile uint32_t*>(fMmioBase + offset);
	const uint32_t result = *address;
	__sync_synchronize();
	*value = result;
	return true;
}


bool
HaikuPspMailboxTransport::WriteRegister(PspV14MailboxRegister reg,
	uint32_t value)
{
	if (!IsInitialized())
		return false;
	const size_t offset = OffsetFor(reg);
	if (offset == SIZE_MAX || offset > fMmioSize
		|| fMmioSize - offset < sizeof(uint32_t)) {
		return false;
	}

	__sync_synchronize();
	volatile uint32_t* address
		= reinterpret_cast<volatile uint32_t*>(fMmioBase + offset);
	*address = value;
	__sync_synchronize();
	return true;
}

} // namespace amdgpu_rdna4
