#include "../kernel/psp_km_ring_transport.h"
#include "../kernel/psp_km_ring.h"

#include <cassert>
#include <cstdint>
#include <cstring>

using namespace amd::rdna4;

struct MemorySync {
	uint32_t toDevice = 0;
	uint32_t toCpu = 0;
	bool failDevice = false;
	bool failCpu = false;
};

static bool SyncDevice(void* context, const PspV14MemoryAllocation*,
	uint64_t, uint64_t)
{
	MemorySync* sync = static_cast<MemorySync*>(context);
	++sync->toDevice;
	return !sync->failDevice;
}

static bool SyncCpu(void* context, const PspV14MemoryAllocation*,
	uint64_t, uint64_t)
{
	MemorySync* sync = static_cast<MemorySync*>(context);
	++sync->toCpu;
	return !sync->failCpu;
}

struct FakeIo {
	uint32_t writePointer = 0;
	uint32_t delayTotal = 0;
	uint8_t* ring = nullptr;
	uint8_t* fence = nullptr;
	bool completeFence = true;
	bool failWritePointer = false;
	bool failRead = false;
};

static bool ReadRegister(void* context, PspV14KmRingRegister reg,
	uint32_t* value)
{
	FakeIo* io = static_cast<FakeIo*>(context);
	if (io->failRead || value == nullptr)
		return false;
	*value = reg == PspV14KmRingRegister::C2pmsg67
		? io->writePointer : kPspV14KmRingReadyMask;
	return true;
}

static bool WriteRegister(void* context, PspV14KmRingRegister reg,
	uint32_t value)
{
	FakeIo* io = static_cast<FakeIo*>(context);
	if (reg != PspV14KmRingRegister::C2pmsg67)
		return true;
	if (io->failWritePointer)
		return false;
	const uint32_t oldPointer = io->writePointer;
	size_t offset = 0;
	uint32_t next = 0;
	assert(GetPspV14KmRingFrameOffset(oldPointer, kPspV14KmRingSize,
		&offset, &next) == PspV14KmRingStatus::Ok);
	PspV14KmRingFrame frame{};
	std::memcpy(&frame, io->ring + offset, sizeof(frame));
	io->writePointer = value;
	if (io->completeFence) {
		uint8_t* fence = io->fence;
		fence[0] = static_cast<uint8_t>(frame.fenceValue);
		fence[1] = static_cast<uint8_t>(frame.fenceValue >> 8);
		fence[2] = static_cast<uint8_t>(frame.fenceValue >> 16);
		fence[3] = static_cast<uint8_t>(frame.fenceValue >> 24);
	}
	return true;
}

static void Delay(void* context, uint32_t milliseconds)
{
	static_cast<FakeIo*>(context)->delayTotal += milliseconds;
}

int main()
{
	uint8_t ringBytes[kPspV14KmRingSize]{};
	uint8_t commandBytes[kPspV14GfxCommandBufferSize]{};
	uint8_t fenceBytes[sizeof(uint32_t)]{};
	int ringHandle = 0, commandHandle = 0, fenceHandle = 0;
	MemorySync ringSync, commandSync, fenceSync;
	PspV14DeviceMemory ring{};
	ring.allocation = {ringBytes, 0x100000, sizeof(ringBytes),
		&ringHandle, PspV14MemoryDomain::Vram};
	ring.providerContext = &ringSync;
	ring.syncForDevice = SyncDevice;
	ring.syncForCpu = SyncCpu;
	ring.acquired = true;
	PspV14DeviceMemory command{};
	command.allocation = {commandBytes, 0x200000, sizeof(commandBytes),
		&commandHandle, PspV14MemoryDomain::Gtt};
	command.providerContext = &commandSync;
	command.syncForDevice = SyncDevice;
	command.syncForCpu = SyncCpu;
	command.acquired = true;
	PspV14DeviceMemory fence{};
	fence.allocation = {fenceBytes, 0x300000, sizeof(fenceBytes),
		&fenceHandle, PspV14MemoryDomain::Gtt};
	fence.providerContext = &fenceSync;
	fence.syncForDevice = SyncDevice;
	fence.syncForCpu = SyncCpu;
	fence.acquired = true;

	FakeIo fake{};
	fake.ring = ringBytes;
	fake.fence = fenceBytes;
	PspV14KmRingControlIo io{&fake, ReadRegister, WriteRegister, Delay};
	PspV14KmRingTransport transport{};
	assert(InitializePspV14KmRingTransport(&transport, &ring, &command,
		&fence, io, 0) == PspV14KmRingTransportStatus::Ok);

	PspV14GfxCommandBuffer cmd{};
	cmd.bytes[0] = 0x00;
	cmd.bytes[1] = 0x04;
	cmd.bytes[2] = 0x00;
	cmd.bytes[3] = 0x00;
	cmd.bytes[4] = 1;
	cmd.bytes[8] = 2;
	uint32_t submittedFence = 0;
	assert(SubmitPspV14KmRingCommand(&transport, &cmd, 4,
		&submittedFence) == PspV14KmRingTransportStatus::Ok);
	assert(submittedFence == 1);
	assert(fake.writePointer == 16);
	assert(std::memcmp(commandBytes, &cmd, sizeof(cmd)) == 0);
	PspV14KmRingFrame frame{};
	std::memcpy(&frame, ringBytes, sizeof(frame));
	assert(frame.commandBufferAddressLow == 0x200000);
	assert(frame.fenceAddressLow == 0x300000);
	assert(frame.fenceValue == 1);
	assert(commandSync.toDevice == 1 && fenceSync.toDevice == 1
		&& ringSync.toDevice == 1);
	assert(fenceSync.toCpu == 1 && commandSync.toCpu == 1);
	uint32_t responseStatus = 99;
	uint32_t sessionId = 99;
	assert(ReadPspV14KmRingResponse(&transport, &responseStatus, &sessionId)
		== PspV14KmRingTransportStatus::Ok);
	assert(responseStatus == 0 && sessionId == 0);
	assert(ReadPspV14KmRingResponse(&transport, nullptr, &sessionId)
		== PspV14KmRingTransportStatus::InvalidArgument);

	// Timeout preserves the in-flight fence; a second submission is blocked
	// until the completion can be observed.
	fake.completeFence = false;
	assert(SubmitPspV14KmRingCommand(&transport, &cmd, 2,
		&submittedFence) == PspV14KmRingTransportStatus::Timeout);
	assert(transport.pending && submittedFence == 2);
	assert(SubmitPspV14KmRingCommand(&transport, &cmd, 2,
		&submittedFence) == PspV14KmRingTransportStatus::Busy);
	fake.completeFence = true;
	// The fake completes the next pointer update; emulate the pending fence
	// completion before retrying the wait.
	fenceBytes[0] = 2;
	assert(WaitPspV14KmRingFence(&transport, 2)
		== PspV14KmRingTransportStatus::Ok);
	assert(!transport.pending);

	ShutdownPspV14KmRingTransport(&transport);
	assert(!transport.initialized);

	FakeIo badPointer{};
	badPointer.ring = ringBytes;
	badPointer.fence = fenceBytes;
	badPointer.writePointer = 1040;
	PspV14KmRingControlIo badIo{&badPointer, ReadRegister, WriteRegister, Delay};
	assert(InitializePspV14KmRingTransport(&transport, &ring, &command,
		&fence, badIo, 0)
		== PspV14KmRingTransportStatus::InvalidWritePointer);

	FakeIo badWrite{};
	badWrite.ring = ringBytes;
	badWrite.fence = fenceBytes;
	badWrite.failWritePointer = true;
	PspV14KmRingControlIo badWriteIo{&badWrite, ReadRegister, WriteRegister, Delay};
	assert(InitializePspV14KmRingTransport(&transport, &ring, &command,
		&fence, badWriteIo, 0) == PspV14KmRingTransportStatus::Ok);
	assert(SubmitPspV14KmRingCommand(&transport, &cmd, 2,
		&submittedFence) == PspV14KmRingTransportStatus::IoError);
	assert(!transport.pending);
	ShutdownPspV14KmRingTransport(&transport);
	return 0;
}
