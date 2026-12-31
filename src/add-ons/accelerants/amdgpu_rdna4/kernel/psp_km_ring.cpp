/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_km_ring.h"

#include <cstring>
#include <limits>

namespace amd::rdna4 {
namespace {

void
WriteLe32(uint8_t* bytes, size_t offset, uint32_t value)
{
	bytes[offset] = static_cast<uint8_t>(value);
	bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
	bytes[offset + 2] = static_cast<uint8_t>(value >> 16);
	bytes[offset + 3] = static_cast<uint8_t>(value >> 24);
}


uint32_t
ReadLe32(const uint8_t* bytes, size_t offset)
{
	return static_cast<uint32_t>(bytes[offset])
		| (static_cast<uint32_t>(bytes[offset + 1]) << 8)
		| (static_cast<uint32_t>(bytes[offset + 2]) << 16)
		| (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}


void
InitializeCommand(PspV14GfxCommandBuffer* command,
	PspV14GfxCommandId commandId)
{
	std::memset(command->bytes, 0, sizeof(command->bytes));
	WriteLe32(command->bytes, 0, kPspV14GfxCommandBufferSize);
	WriteLe32(command->bytes, 4, kPspV14GfxCommandBufferVersion);
	WriteLe32(command->bytes, 8, static_cast<uint32_t>(commandId));
}


bool
AddressRangeValid(uint64_t address, uint32_t size)
{
	return address != 0 && size != 0
		&& address <= std::numeric_limits<uint64_t>::max() - (size - 1);
}

} // namespace


PspV14KmRingStatus
BuildPspV14KmRingFrame(uint64_t commandBufferMcAddress,
	uint64_t fenceMcAddress, uint32_t fenceValue,
	PspV14KmRingFrame* frame)
{
	if (frame == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	if (commandBufferMcAddress == 0 || fenceMcAddress == 0
		|| (commandBufferMcAddress & 0xfff) != 0
		|| (fenceMcAddress & 0x3) != 0) {
		return PspV14KmRingStatus::InvalidAddress;
	}

	PspV14KmRingFrame result = {};
	result.commandBufferAddressLow
		= static_cast<uint32_t>(commandBufferMcAddress);
	result.commandBufferAddressHigh
		= static_cast<uint32_t>(commandBufferMcAddress >> 32);
	result.fenceAddressLow = static_cast<uint32_t>(fenceMcAddress);
	result.fenceAddressHigh = static_cast<uint32_t>(fenceMcAddress >> 32);
	result.fenceValue = fenceValue;
	*frame = result;
	return PspV14KmRingStatus::Ok;
}


PspV14KmRingStatus
GetPspV14KmRingFrameOffset(uint32_t writePointerDwords,
	uint32_t ringSizeBytes, size_t* frameOffset,
	uint32_t* nextWritePointerDwords)
{
	if (frameOffset == nullptr || nextWritePointerDwords == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	if (ringSizeBytes < kPspV14KmRingFrameSize
		|| ringSizeBytes % kPspV14KmRingFrameSize != 0
		|| ringSizeBytes % sizeof(uint32_t) != 0) {
		return PspV14KmRingStatus::InvalidSize;
	}

	const uint32_t ringSizeDwords = ringSizeBytes / sizeof(uint32_t);
	const uint32_t frameSizeDwords
		= kPspV14KmRingFrameSize / sizeof(uint32_t);
	// Linux PSP treats a pointer exactly at ringSizeDwords as a wrapped
	// pointer to the first frame. Values beyond that are corrupt, not modulo
	// wrapped, and must be rejected.
	if (writePointerDwords > ringSizeDwords
		|| writePointerDwords % frameSizeDwords != 0) {
		return PspV14KmRingStatus::InvalidWritePointer;
	}
	const uint32_t normalizedPointer = writePointerDwords == ringSizeDwords
		? 0 : writePointerDwords;
	const size_t offset
		= static_cast<size_t>(normalizedPointer / frameSizeDwords)
			* kPspV14KmRingFrameSize;
	const uint32_t next
		= normalizedPointer + frameSizeDwords >= ringSizeDwords
			? 0 : normalizedPointer + frameSizeDwords;
	*frameOffset = offset;
	*nextWritePointerDwords = next;
	return PspV14KmRingStatus::Ok;
}


PspV14KmRingStatus
BuildPspV14LoadTaCommand(uint64_t taMcAddress, uint32_t taSize,
	uint64_t sharedBufferMcAddress, uint32_t sharedBufferSize,
	bool loadAsd, PspV14GfxCommandBuffer* command)
{
	if (command == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	if (!AddressRangeValid(taMcAddress, taSize)
		|| (taMcAddress & 0xfff) != 0) {
		return PspV14KmRingStatus::InvalidAddress;
	}
	if ((sharedBufferSize == 0 && sharedBufferMcAddress != 0)
		|| (sharedBufferSize != 0
			&& (!AddressRangeValid(sharedBufferMcAddress, sharedBufferSize)
				|| (sharedBufferMcAddress & 0xfff) != 0
				|| (sharedBufferSize & 0xfff) != 0))) {
		return PspV14KmRingStatus::InvalidSize;
	}

	InitializeCommand(command, loadAsd
		? PspV14GfxCommandId::LoadAsd : PspV14GfxCommandId::LoadTa);
	WriteLe32(command->bytes, 28, static_cast<uint32_t>(taMcAddress));
	WriteLe32(command->bytes, 32, static_cast<uint32_t>(taMcAddress >> 32));
	WriteLe32(command->bytes, 36, taSize);
	WriteLe32(command->bytes, 40,
		static_cast<uint32_t>(sharedBufferMcAddress));
	WriteLe32(command->bytes, 44,
		static_cast<uint32_t>(sharedBufferMcAddress >> 32));
	WriteLe32(command->bytes, 48, sharedBufferSize);
	return PspV14KmRingStatus::Ok;
}


PspV14KmRingStatus
BuildPspV14UnloadTaCommand(uint32_t sessionId,
	PspV14GfxCommandBuffer* command)
{
	if (command == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	if (sessionId == 0)
		return PspV14KmRingStatus::InvalidArgument;
	InitializeCommand(command, PspV14GfxCommandId::UnloadTa);
	WriteLe32(command->bytes, 28, sessionId);
	return PspV14KmRingStatus::Ok;
}


PspV14KmRingStatus
BuildPspV14InvokeCommand(uint32_t sessionId, uint32_t taCommandId,
	PspV14GfxCommandBuffer* command)
{
	if (command == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	if (sessionId == 0)
		return PspV14KmRingStatus::InvalidArgument;
	InitializeCommand(command, PspV14GfxCommandId::InvokeCommand);
	WriteLe32(command->bytes, 28, sessionId);
	WriteLe32(command->bytes, 32, taCommandId);
	return PspV14KmRingStatus::Ok;
}


PspV14KmRingStatus
ReadPspV14GfxResponse(const PspV14GfxCommandBuffer* command,
	uint32_t* status, uint32_t* sessionId)
{
	if (command == nullptr || status == nullptr || sessionId == nullptr)
		return PspV14KmRingStatus::InvalidArgument;
	const uint32_t bufferSize = ReadLe32(command->bytes, 0);
	const uint32_t version = ReadLe32(command->bytes, 4);
	if (bufferSize != kPspV14GfxCommandBufferSize
		|| version != kPspV14GfxCommandBufferVersion) {
		return PspV14KmRingStatus::InvalidSize;
	}
	const uint32_t responseStatus = ReadLe32(command->bytes, 864);
	const uint32_t responseSession = ReadLe32(command->bytes, 868);
	*status = responseStatus;
	*sessionId = responseSession;
	return PspV14KmRingStatus::Ok;
}

} // namespace amd::rdna4
