/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_PLATFORM_H
#define AMDGPU_RDNA4_PSP_PLATFORM_H

#include "psp_bootloader.h"
#include "psp_dma_staging.h"

namespace amd::rdna4 {

enum class PspV14MailboxRegister {
	C2pmsg35,
	C2pmsg36,
	C2pmsg81
};

struct PspV14MailboxIo {
	void* context;
	bool (*readRegister)(void* context, PspV14MailboxRegister reg,
		uint32_t* value);
	bool (*writeRegister)(void* context, PspV14MailboxRegister reg,
		uint32_t value);
	void (*delayMilliseconds)(void* context, uint32_t milliseconds);
};

// Combines the DMA staging callbacks with an independently supplied mailbox
// transport. The transport is deliberately abstract: no register offsets or
// MMIO mapping are assumed by this layer.
struct PspV14PlatformContext {
	PspDmaStagingBuffer* staging;
	PspV14MailboxIo mailbox;
};

bool BuildPspV14BootloaderOps(PspV14PlatformContext* context,
	PspV14BootloaderOps* ops);

} // namespace amd::rdna4

#endif
