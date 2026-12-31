/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_km_ring_transport.h"

#include "psp_km_ring.h"

#include <cstring>

namespace amd::rdna4 {
namespace {

void
WriteLe32(uint8_t* bytes, uint32_t value)
{
	bytes[0] = static_cast<uint8_t>(value);
	bytes[1] = static_cast<uint8_t>(value >> 8);
	bytes[2] = static_cast<uint8_t>(value >> 16);
	bytes[3] = static_cast<uint8_t>(value >> 24);
}


uint32_t
ReadLe32(const uint8_t* bytes)
{
	return static_cast<uint32_t>(bytes[0])
		| (static_cast<uint32_t>(bytes[1]) << 8)
		| (static_cast<uint32_t>(bytes[2]) << 16)
		| (static_cast<uint32_t>(bytes[3]) << 24);
}


bool
IsValidMemory(const PspV14DeviceMemory* memory, uint64_t minimumSize)
{
	return memory != nullptr && memory->acquired
		&& memory->allocation.cpuAddress != nullptr
		&& memory->allocation.size >= minimumSize
		&& (memory->allocation.domain == PspV14MemoryDomain::Vram
			|| memory->allocation.domain == PspV14MemoryDomain::Gtt);
}

} // namespace


PspV14KmRingTransportStatus
InitializePspV14KmRingTransport(PspV14KmRingTransport* transport,
	PspV14DeviceMemory* ringMemory, PspV14DeviceMemory* commandMemory,
	PspV14DeviceMemory* fenceMemory, const PspV14KmRingControlIo& io,
	uint32_t initialFenceValue)
{
	if (transport == nullptr || transport->initialized
		|| ringMemory == nullptr || commandMemory == nullptr
		|| fenceMemory == nullptr || io.readRegister == nullptr
		|| io.writeRegister == nullptr || io.delayMilliseconds == nullptr) {
		return PspV14KmRingTransportStatus::InvalidArgument;
	}
	if (!IsValidMemory(ringMemory, kPspV14KmRingSize)
		|| !IsValidMemory(commandMemory, kPspV14GfxCommandBufferSize)
		|| !IsValidMemory(fenceMemory, sizeof(uint32_t))) {
		return PspV14KmRingTransportStatus::InvalidMemory;
	}

	uint64_t ringAddress = 0;
	uint64_t commandAddress = 0;
	uint64_t fenceAddress = 0;
	if (GetPspV14DeviceMemoryAddress(ringMemory, 0,
			kPspV14KmRingSize, &ringAddress) != PspV14DeviceMemoryStatus::Ok
		|| GetPspV14DeviceMemoryAddress(commandMemory, 0,
			kPspV14GfxCommandBufferSize, &commandAddress)
			!= PspV14DeviceMemoryStatus::Ok
		|| GetPspV14DeviceMemoryAddress(fenceMemory, 0,
			sizeof(uint32_t), &fenceAddress) != PspV14DeviceMemoryStatus::Ok
		|| (ringAddress & 0xfff) != 0 || (commandAddress & 0xfff) != 0
		|| (fenceAddress & 0x3) != 0) {
		return PspV14KmRingTransportStatus::InvalidMemory;
	}

	uint32_t writePointer = 0;
	if (ReadPspV14KmRingWritePointer(io, &writePointer)
		!= PspV14KmRingControlStatus::Ok) {
		return PspV14KmRingTransportStatus::IoError;
	}
	size_t frameOffset = 0;
	uint32_t nextPointer = 0;
	if (GetPspV14KmRingFrameOffset(writePointer, kPspV14KmRingSize,
			&frameOffset, &nextPointer) != PspV14KmRingStatus::Ok) {
		return PspV14KmRingTransportStatus::InvalidWritePointer;
	}

	PspV14KmRingTransport result{};
	result.ringMemory = ringMemory;
	result.commandMemory = commandMemory;
	result.fenceMemory = fenceMemory;
	result.controlIo = io;
	result.nextFenceValue = initialFenceValue;
	result.initialized = true;
	*transport = result;
	return PspV14KmRingTransportStatus::Ok;
}


PspV14KmRingTransportStatus
SubmitPspV14KmRingCommand(PspV14KmRingTransport* transport,
	const PspV14GfxCommandBuffer* command, uint32_t timeoutMs,
	uint32_t* submittedFenceValue)
{
	if (transport == nullptr || !transport->initialized || command == nullptr
		|| submittedFenceValue == nullptr || timeoutMs == 0) {
		return PspV14KmRingTransportStatus::InvalidArgument;
	}
	if (transport->pending)
		return PspV14KmRingTransportStatus::Busy;

	PspV14DeviceMemory* ring = transport->ringMemory;
	PspV14DeviceMemory* commandMemory = transport->commandMemory;
	PspV14DeviceMemory* fenceMemory = transport->fenceMemory;
	if (!IsValidMemory(ring, kPspV14KmRingSize)
		|| !IsValidMemory(commandMemory, kPspV14GfxCommandBufferSize)
		|| !IsValidMemory(fenceMemory, sizeof(uint32_t))) {
		return PspV14KmRingTransportStatus::InvalidMemory;
	}

	uint64_t commandAddress = 0;
	uint64_t fenceAddress = 0;
	if (GetPspV14DeviceMemoryAddress(commandMemory, 0,
			kPspV14GfxCommandBufferSize, &commandAddress)
			!= PspV14DeviceMemoryStatus::Ok
		|| GetPspV14DeviceMemoryAddress(fenceMemory, 0,
			sizeof(uint32_t), &fenceAddress) != PspV14DeviceMemoryStatus::Ok) {
		return PspV14KmRingTransportStatus::InvalidMemory;
	}

	uint32_t fenceValue = transport->nextFenceValue + 1;
	std::memcpy(commandMemory->allocation.cpuAddress, command,
		sizeof(*command));
	WriteLe32(static_cast<uint8_t*>(fenceMemory->allocation.cpuAddress),
		transport->nextFenceValue);

	uint32_t writePointer = 0;
	if (ReadPspV14KmRingWritePointer(transport->controlIo, &writePointer)
		!= PspV14KmRingControlStatus::Ok) {
		return PspV14KmRingTransportStatus::IoError;
	}
	size_t frameOffset = 0;
	uint32_t nextPointer = 0;
	if (GetPspV14KmRingFrameOffset(writePointer, kPspV14KmRingSize,
			&frameOffset, &nextPointer) != PspV14KmRingStatus::Ok) {
		return PspV14KmRingTransportStatus::InvalidWritePointer;
	}

	PspV14KmRingFrame frame{};
	if (BuildPspV14KmRingFrame(commandAddress, fenceAddress, fenceValue,
			&frame) != PspV14KmRingStatus::Ok) {
		return PspV14KmRingTransportStatus::InvalidMemory;
	}
	std::memcpy(static_cast<uint8_t*>(ring->allocation.cpuAddress)
		+ frameOffset, &frame, sizeof(frame));

	if (SyncPspV14DeviceMemoryForDevice(commandMemory, 0,
			kPspV14GfxCommandBufferSize) != PspV14DeviceMemoryStatus::Ok
		|| SyncPspV14DeviceMemoryForDevice(fenceMemory, 0,
			sizeof(uint32_t)) != PspV14DeviceMemoryStatus::Ok
		|| SyncPspV14DeviceMemoryForDevice(ring, frameOffset,
			sizeof(frame)) != PspV14DeviceMemoryStatus::Ok) {
		return PspV14KmRingTransportStatus::IoError;
	}

	if (WritePspV14KmRingWritePointer(transport->controlIo, nextPointer,
			kPspV14KmRingSize) != PspV14KmRingControlStatus::Ok) {
		return PspV14KmRingTransportStatus::IoError;
	}

	transport->nextFenceValue = fenceValue;
	transport->pendingFenceValue = fenceValue;
	transport->pending = true;
	*submittedFenceValue = fenceValue;
	return WaitPspV14KmRingFence(transport, timeoutMs);
}


PspV14KmRingTransportStatus
WaitPspV14KmRingFence(PspV14KmRingTransport* transport, uint32_t timeoutMs)
{
	if (transport == nullptr || !transport->initialized || timeoutMs == 0)
		return PspV14KmRingTransportStatus::InvalidArgument;
	if (!transport->pending)
		return PspV14KmRingTransportStatus::Ok;

	for (uint32_t elapsed = 0; elapsed < timeoutMs; ++elapsed) {
		if (SyncPspV14DeviceMemoryForCpu(transport->fenceMemory, 0,
				sizeof(uint32_t)) != PspV14DeviceMemoryStatus::Ok) {
			return PspV14KmRingTransportStatus::IoError;
		}
		const uint32_t fenceValue = ReadLe32(
			static_cast<const uint8_t*>(
				transport->fenceMemory->allocation.cpuAddress));
		if (fenceValue == transport->pendingFenceValue) {
			if (SyncPspV14DeviceMemoryForCpu(transport->commandMemory, 0,
					kPspV14GfxCommandBufferSize)
				!= PspV14DeviceMemoryStatus::Ok) {
				return PspV14KmRingTransportStatus::IoError;
			}
			transport->pending = false;
			return PspV14KmRingTransportStatus::Ok;
		}
		transport->controlIo.delayMilliseconds(
			transport->controlIo.context, 1);
	}
	return PspV14KmRingTransportStatus::Timeout;
}


PspV14KmRingTransportStatus
ReadPspV14KmRingResponse(const PspV14KmRingTransport* transport,
	uint32_t* responseStatus, uint32_t* sessionId)
{
	if (transport == nullptr || !transport->initialized
		|| transport->pending || responseStatus == nullptr
		|| sessionId == nullptr
		|| !IsValidMemory(transport->commandMemory,
			kPspV14GfxCommandBufferSize)) {
		return PspV14KmRingTransportStatus::InvalidArgument;
	}
	PspV14GfxCommandBuffer command{};
	std::memcpy(&command, transport->commandMemory->allocation.cpuAddress,
		sizeof(command));
	return ReadPspV14GfxResponse(&command, responseStatus, sessionId)
		== PspV14KmRingStatus::Ok
		? PspV14KmRingTransportStatus::Ok
		: PspV14KmRingTransportStatus::InvalidMemory;
}


void
ShutdownPspV14KmRingTransport(PspV14KmRingTransport* transport)
{
	if (transport == nullptr || transport->pending)
		return;
	*transport = {};
}

} // namespace amd::rdna4
