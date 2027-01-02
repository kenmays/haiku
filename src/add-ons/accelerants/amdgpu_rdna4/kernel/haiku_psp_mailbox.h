/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Writable, serialized PSP 14.x MP0 mailbox transport.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_PSP_MAILBOX_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_PSP_MAILBOX_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "psp_platform.h"

namespace amdgpu_rdna4 {

class HaikuPspMailboxTransport {
public:
	HaikuPspMailboxTransport();
	~HaikuPspMailboxTransport();

	bool Initialize(volatile uint8_t* mmioBase, size_t mmioSize,
		uint32_t mp0BaseDwordOffset);
	status_t Shutdown();
	bool IsInitialized() const;
	amd::rdna4::PspV14MailboxIo Io();

private:
	static bool ReadCallback(void* context,
		amd::rdna4::PspV14MailboxRegister reg, uint32_t* value);
	static bool WriteCallback(void* context,
		amd::rdna4::PspV14MailboxRegister reg, uint32_t value);
	static void DelayCallback(void* context, uint32_t milliseconds);
	static bool LockCallback(void* context);
	static void UnlockCallback(void* context);

	bool ReadRegister(amd::rdna4::PspV14MailboxRegister reg,
		uint32_t* value) const;
	bool WriteRegister(amd::rdna4::PspV14MailboxRegister reg,
		uint32_t value);
	size_t OffsetFor(amd::rdna4::PspV14MailboxRegister reg) const;

	sem_id fLock;
	volatile uint8_t* fMmioBase;
	size_t fMmioSize;
	size_t fOffsets[8];
	bool fInitialized;
};

} // namespace amdgpu_rdna4

#endif
