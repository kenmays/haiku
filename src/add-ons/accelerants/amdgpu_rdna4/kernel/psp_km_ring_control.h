/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_KM_RING_CONTROL_H
#define AMDGPU_RDNA4_PSP_KM_RING_CONTROL_H

#include <cstdint>

#include "psp_device_memory.h"

namespace amd::rdna4 {

struct PspV14MailboxIo;

constexpr uint32_t kPspV14KmRingReadyMask = 0x80000000;
constexpr uint32_t kPspV14KmRingCreateCommand = 0x00020000;
constexpr uint32_t kPspV14KmRingDestroyCommand = 0x00030000;

enum class PspV14KmRingRegister : uint8_t {
	C2pmsg64,
	C2pmsg67,
	C2pmsg69,
	C2pmsg70,
	C2pmsg71
};

struct PspV14KmRingControlIo {
	void* context;
	bool (*readRegister)(void* context, PspV14KmRingRegister reg,
		uint32_t* value);
	bool (*writeRegister)(void* context, PspV14KmRingRegister reg,
		uint32_t value);
	void (*delayMilliseconds)(void* context, uint32_t milliseconds);
};

enum class PspV14KmRingControlStatus {
	Ok,
	InvalidArgument,
	InvalidAddress,
	InvalidSize,
	IoError,
	Timeout
};

// Models the non-SR-IOV PSP 14 GPCOM ring create/destroy protocol. The caller
// must provide a PSP-visible VRAM/GTT allocation and its MC address, aligned
// to 4 KiB. This is not a GPU virtual address. The
// callbacks are injected; this module performs no MMIO itself.
PspV14KmRingControlStatus CreatePspV14KmRing(uint64_t ringMcAddress,
	uint32_t ringSizeBytes, uint32_t timeoutMs,
	const PspV14KmRingControlIo& io);
// These overloads bind ring creation/destruction to an owned VRAM/GTT object.
// The allocation must remain alive after a failed create/destroy so cleanup
// can be retried; successful destroy releases it.
PspV14KmRingControlStatus CreatePspV14KmRing(PspV14DeviceMemory* ringMemory,
	uint32_t timeoutMs, const PspV14KmRingControlIo& io);
PspV14KmRingControlStatus DestroyPspV14KmRing(PspV14DeviceMemory* ringMemory,
	uint32_t timeoutMs, const PspV14KmRingControlIo& io);

PspV14KmRingControlStatus DestroyPspV14KmRing(uint32_t timeoutMs,
	const PspV14KmRingControlIo& io);

// Bridges the KM ring protocol to the common PSP mailbox callback object.
// The mailbox object must outlive the returned control IO context.
bool BuildPspV14KmRingControlIo(PspV14MailboxIo* mailbox,
	PspV14KmRingControlIo* io);

PspV14KmRingControlStatus ReadPspV14KmRingWritePointer(
	const PspV14KmRingControlIo& io, uint32_t* writePointerDwords);
PspV14KmRingControlStatus WritePspV14KmRingWritePointer(
	const PspV14KmRingControlIo& io, uint32_t writePointerDwords,
	uint32_t ringSizeBytes);

} // namespace amd::rdna4

#endif
