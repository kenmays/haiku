/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_KM_RING_H
#define AMDGPU_RDNA4_PSP_KM_RING_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

constexpr size_t kPspV14KmRingSize = 0x1000;
constexpr size_t kPspV14KmRingFrameSize = 64;
constexpr size_t kPspV14GfxCommandBufferSize = 1024;
constexpr uint32_t kPspV14GfxCommandBufferVersion = 1;

enum class PspV14GfxCommandId : uint32_t {
	LoadTa = 0x01,
	UnloadTa = 0x02,
	InvokeCommand = 0x03,
	LoadAsd = 0x04
};

struct PspV14KmRingFrame {
	uint32_t commandBufferAddressLow;
	uint32_t commandBufferAddressHigh;
	uint32_t commandBufferSize;
	uint32_t fenceAddressLow;
	uint32_t fenceAddressHigh;
	uint32_t fenceValue;
	uint32_t sessionIdLow;
	uint32_t sessionIdHigh;
	uint8_t vmid;
	uint8_t frameType;
	uint8_t reserved1[2];
	uint32_t reserved2[7];
};

static_assert(sizeof(PspV14KmRingFrame) == kPspV14KmRingFrameSize,
	"PSP KM ring frame must match the PSP GFX interface");

struct PspV14GfxCommandBuffer {
	uint8_t bytes[kPspV14GfxCommandBufferSize];
};

static_assert(sizeof(PspV14GfxCommandBuffer)
	== kPspV14GfxCommandBufferSize,
	"PSP GPCOM command buffer must be exactly 1 KiB");

enum class PspV14KmRingStatus {
	Ok,
	InvalidArgument,
	InvalidAddress,
	InvalidSize,
	InvalidWritePointer,
	BufferTooSmall
};

// Builds the 64-byte GPCOM frame using PSP-visible memory-controller addresses.
// The command buffer must be 4 KiB aligned; the fence must be 4-byte aligned.
PspV14KmRingStatus BuildPspV14KmRingFrame(uint64_t commandBufferMcAddress,
	uint64_t fenceMcAddress, uint32_t fenceValue,
	PspV14KmRingFrame* frame);

// Converts the PSP's dword write pointer into a byte offset for a ring made
// of 64-byte frames. The pointer must be frame-aligned; the next pointer wraps
// at ringSizeBytes. This does not check ring occupancy or submit MMIO.
PspV14KmRingStatus GetPspV14KmRingFrameOffset(uint32_t writePointerDwords,
	uint32_t ringSizeBytes, size_t* frameOffset,
	uint32_t* nextWritePointerDwords);

// Builds zero-filled 1 KiB PSP GPCOM command buffers. Addresses are PSP-visible
// memory-controller addresses from VRAM/GTT allocations, not GPU virtual addresses.
// No DMA mapping, cache maintenance, ring submission or MMIO occurs.
PspV14KmRingStatus BuildPspV14LoadTaCommand(uint64_t taMcAddress,
	uint32_t taSize, uint64_t sharedBufferMcAddress,
	uint32_t sharedBufferSize, bool loadAsd,
	PspV14GfxCommandBuffer* command);
PspV14KmRingStatus BuildPspV14UnloadTaCommand(uint32_t sessionId,
	PspV14GfxCommandBuffer* command);
PspV14KmRingStatus BuildPspV14InvokeCommand(uint32_t sessionId,
	uint32_t taCommandId, PspV14GfxCommandBuffer* command);

// Read only after the ring fence indicates completion. The response fields
// are at byte offsets 864 (status) and 868 (TA session ID).
PspV14KmRingStatus ReadPspV14GfxResponse(
	const PspV14GfxCommandBuffer* command, uint32_t* status,
	uint32_t* sessionId);

} // namespace amd::rdna4

#endif
