/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_PLATFORM_H
#define AMDGPU_RDNA4_PSP_PLATFORM_H

#include <stddef.h>

#include "psp_bootloader.h"

namespace amd::rdna4 {

enum class PspV14MailboxRegister {
	C2pmsg35,
	C2pmsg36,
	C2pmsg64,
	C2pmsg67,
	C2pmsg69,
	C2pmsg70,
	C2pmsg71,
	C2pmsg81
};

// Converts the MP0 base and PSP 14 register index to a byte offset in the
// BAR5 register mapping. The base is a normalized dword offset from IP
// Discovery; this helper does not perform MMIO.
bool GetPspV14MailboxRegisterByteOffset(uint32_t mp0BaseDwordOffset,
	PspV14MailboxRegister reg, size_t mmioSize, size_t* byteOffset);

struct PspV14MailboxIo {
	void* context;
	bool (*readRegister)(void* context, PspV14MailboxRegister reg,
		uint32_t* value);
	bool (*writeRegister)(void* context, PspV14MailboxRegister reg,
		uint32_t value);
	void (*delayMilliseconds)(void* context, uint32_t milliseconds);
	bool (*lock)(void* context);
	void (*unlock)(void* context);
};

// Read-only MMIO transport. It intentionally exposes no write operation and
// is suitable only for diagnostics after BAR5 and the MP0 base are verified.
class PspV14MmioMailboxReader {
public:
	PspV14MmioMailboxReader();
	bool Initialize(volatile uint8_t* mmioBase, size_t mmioSize,
		uint32_t mp0BaseDwordOffset);
	void Shutdown();
	bool IsInitialized() const;
	PspV14MailboxIo Io();

private:
	static bool ReadRegisterCallback(void* context,
		PspV14MailboxRegister reg, uint32_t* value);
	bool ReadRegister(PspV14MailboxRegister reg, uint32_t* value) const;

	volatile uint8_t* fMmioBase;
	size_t fMmioSize;
	size_t fC2pmsg35Offset;
	size_t fC2pmsg36Offset;
	size_t fC2pmsg64Offset;
	size_t fC2pmsg67Offset;
	size_t fC2pmsg69Offset;
	size_t fC2pmsg70Offset;
	size_t fC2pmsg71Offset;
	size_t fC2pmsg81Offset;
	bool fInitialized;
};

struct PspV14KmRingMailboxSnapshot {
	uint32_t c2pmsg64;
	uint32_t c2pmsg67;
	bool ringReady;
	uint32_t writePointerDwords;
};

// Read-only ring diagnostics; does not create, destroy or advance the ring.
bool ReadPspV14KmRingMailboxSnapshot(const PspV14MailboxIo& mailbox,
	PspV14KmRingMailboxSnapshot* snapshot);

struct PspV14MailboxSnapshot {
	uint32_t c2pmsg35;
	uint32_t c2pmsg81;
	bool bootloaderReady;
	bool secureOsAlive;
};

// Read-only diagnostic: reads the ready/status and sign-of-life registers.
// This function never writes to the mailbox or starts firmware.
bool ReadPspV14MailboxSnapshot(const PspV14MailboxIo& mailbox,
	PspV14MailboxSnapshot* snapshot);

// Combines the DMA staging callbacks with an independently supplied mailbox
// transport. The transport is deliberately abstract: no register offsets or
// MMIO mapping are assumed by this layer.
struct PspV14PlatformContext {
	void* stagingContext;
	bool (*clearStagingBuffer)(void* context);
	bool (*copyToStagingBuffer)(void* context, const uint8_t* data,
		uint32_t size);
	bool (*syncStagingBufferForDevice)(void* context);
	PspV14MailboxIo mailbox;
};

bool BuildPspV14BootloaderOps(PspV14PlatformContext* context,
	PspV14BootloaderOps* ops);

} // namespace amd::rdna4

#endif
