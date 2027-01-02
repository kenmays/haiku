/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_KM_RING_TRANSPORT_H
#define AMDGPU_RDNA4_PSP_KM_RING_TRANSPORT_H

#include "psp_device_memory.h"
#include "psp_km_ring.h"
#include "psp_km_ring_control.h"

namespace amd::rdna4 {

enum class PspV14KmRingTransportStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidMemory,
	InvalidWritePointer,
	IoError,
	Timeout,
	Busy
};

struct PspV14KmRingTransport {
	PspV14DeviceMemory* ringMemory;
	PspV14DeviceMemory* commandMemory;
	PspV14DeviceMemory* fenceMemory;
	PspV14KmRingControlIo controlIo;
	uint32_t nextFenceValue;
	uint32_t pendingFenceValue;
	bool pending;
	bool initialized;
};

// Initializes a serialized, one-command-at-a-time GPCOM transport. The PSP
// KM ring must already be created. The transport object must be zero-initialized.
// All memory objects and the mailbox context
// must outlive the transport. The caller must serialize all transport calls.
PspV14KmRingTransportStatus InitializePspV14KmRingTransport(
	PspV14KmRingTransport* transport, PspV14DeviceMemory* ringMemory,
	PspV14DeviceMemory* commandMemory, PspV14DeviceMemory* fenceMemory,
	const PspV14KmRingControlIo& io, uint32_t initialFenceValue);

// Copies a prepared 1 KiB GFX command, writes one ring frame and advances the
// PSP write pointer. A timeout leaves the command pending; call WaitFence()
// to retry before submitting another command.
PspV14KmRingTransportStatus SubmitPspV14KmRingCommand(
	PspV14KmRingTransport* transport,
	const PspV14GfxCommandBuffer* command, uint32_t timeoutMs,
	uint32_t* submittedFenceValue);
PspV14KmRingTransportStatus WaitPspV14KmRingFence(
	PspV14KmRingTransport* transport, uint32_t timeoutMs);
PspV14KmRingTransportStatus ReadPspV14KmRingResponse(
	const PspV14KmRingTransport* transport, uint32_t* responseStatus,
	uint32_t* sessionId);
void ShutdownPspV14KmRingTransport(PspV14KmRingTransport* transport);

} // namespace amd::rdna4

#endif
