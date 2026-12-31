#include "../kernel/psp_km_ring.h"

#include <cassert>
#include <cstdint>
#include <cstring>

using namespace amd::rdna4;

static uint32_t ReadLe32(const uint8_t* bytes, size_t offset)
{
	return static_cast<uint32_t>(bytes[offset])
		| (static_cast<uint32_t>(bytes[offset + 1]) << 8)
		| (static_cast<uint32_t>(bytes[offset + 2]) << 16)
		| (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

int main()
{
	PspV14KmRingFrame frame;
	std::memset(&frame, 0xa5, sizeof(frame));
	assert(BuildPspV14KmRingFrame(0x123456789abc000ULL,
		0x0000000fedcba000ULL, 0x1234, &frame) == PspV14KmRingStatus::Ok);
	assert(frame.commandBufferAddressLow == 0x89abc000U);
	assert(frame.commandBufferAddressHigh == 0x01234567U);
	assert(frame.fenceAddressLow == 0xedcba000U);
	assert(frame.fenceAddressHigh == 0xfU);
	assert(frame.fenceValue == 0x1234);
	assert(frame.commandBufferSize == 0);
	assert(frame.vmid == 0 && frame.frameType == 0);
	for (uint8_t value : frame.reserved1) assert(value == 0);
	for (uint32_t value : frame.reserved2) assert(value == 0);
	assert(BuildPspV14KmRingFrame(0, 0x1000, 1, &frame)
		== PspV14KmRingStatus::InvalidAddress);
	assert(BuildPspV14KmRingFrame(0x1001, 0x1000, 1, &frame)
		== PspV14KmRingStatus::InvalidAddress);
	assert(BuildPspV14KmRingFrame(0x1000, 0x1001, 1, &frame)
		== PspV14KmRingStatus::InvalidAddress);
	assert(BuildPspV14KmRingFrame(0x1000, 0x1000, 1, nullptr)
		== PspV14KmRingStatus::InvalidArgument);

	size_t offset = 99;
	uint32_t next = 99;
	assert(GetPspV14KmRingFrameOffset(0, 4096, &offset, &next)
		== PspV14KmRingStatus::Ok);
	assert(offset == 0 && next == 16);
	assert(GetPspV14KmRingFrameOffset(1008, 4096, &offset, &next)
		== PspV14KmRingStatus::Ok);
	assert(offset == 4032 && next == 0);
	assert(GetPspV14KmRingFrameOffset(16, 4096, &offset, &next)
		== PspV14KmRingStatus::Ok);
	assert(offset == 64 && next == 32);
	assert(GetPspV14KmRingFrameOffset(1, 4096, &offset, &next)
		== PspV14KmRingStatus::InvalidWritePointer);
	assert(GetPspV14KmRingFrameOffset(1024, 4096, &offset, &next)
		== PspV14KmRingStatus::Ok);
	assert(offset == 0 && next == 16);
	assert(GetPspV14KmRingFrameOffset(1040, 4096, &offset, &next)
		== PspV14KmRingStatus::InvalidWritePointer);
	assert(GetPspV14KmRingFrameOffset(0, 63, &offset, &next)
		== PspV14KmRingStatus::InvalidSize);
	assert(GetPspV14KmRingFrameOffset(0, 4096, nullptr, &next)
		== PspV14KmRingStatus::InvalidArgument);

	PspV14GfxCommandBuffer command;
	std::memset(&command, 0xa5, sizeof(command));
	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0x98765000, 0x4000, false, &command) == PspV14KmRingStatus::Ok);
	assert(ReadLe32(command.bytes, 0) == 1024);
	assert(ReadLe32(command.bytes, 4) == 1);
	assert(ReadLe32(command.bytes, 8) == 1);
	assert(ReadLe32(command.bytes, 28) == 0x12345000);
	assert(ReadLe32(command.bytes, 32) == 0);
	assert(ReadLe32(command.bytes, 36) == 0x2000);
	assert(ReadLe32(command.bytes, 40) == 0x98765000);
	assert(ReadLe32(command.bytes, 48) == 0x4000);
	assert(ReadLe32(command.bytes, 864) == 0);
	for (size_t i = 52; i < 864; ++i) assert(command.bytes[i] == 0);

	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0, 0, true, &command) == PspV14KmRingStatus::Ok);
	assert(ReadLe32(command.bytes, 8) == 4);
	assert(BuildPspV14LoadTaCommand(0x12345001, 0x2000,
		0, 0, false, &command) == PspV14KmRingStatus::InvalidAddress);
	assert(BuildPspV14LoadTaCommand(0x12345000, 0,
		0, 0, false, &command) == PspV14KmRingStatus::InvalidAddress);
	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0x1000, 0, false, &command) == PspV14KmRingStatus::InvalidSize);
	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0x1001, 0x1000, false, &command) == PspV14KmRingStatus::InvalidSize);
	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0x2000, 0x1001, false, &command) == PspV14KmRingStatus::InvalidSize);
	assert(BuildPspV14LoadTaCommand(0x12345000, 0x2000,
		0, 0, false, nullptr) == PspV14KmRingStatus::InvalidArgument);

	assert(BuildPspV14UnloadTaCommand(0x55aa, &command)
		== PspV14KmRingStatus::Ok);
	assert(ReadLe32(command.bytes, 8) == 2);
	assert(ReadLe32(command.bytes, 28) == 0x55aa);
	assert(BuildPspV14UnloadTaCommand(0, &command)
		== PspV14KmRingStatus::InvalidArgument);

	assert(BuildPspV14InvokeCommand(0x123, 0x456, &command)
		== PspV14KmRingStatus::Ok);
	assert(ReadLe32(command.bytes, 8) == 3);
	assert(ReadLe32(command.bytes, 28) == 0x123);
	assert(ReadLe32(command.bytes, 32) == 0x456);
	assert(BuildPspV14InvokeCommand(0, 1, &command)
		== PspV14KmRingStatus::InvalidArgument);

	// The response is read only after the caller observes fence completion.
	command.bytes[864] = 0x78;
	command.bytes[865] = 0x56;
	command.bytes[866] = 0x34;
	command.bytes[867] = 0x12;
	command.bytes[868] = 0xef;
	command.bytes[869] = 0xcd;
	command.bytes[870] = 0xab;
	command.bytes[871] = 0x90;
	uint32_t responseStatus = 0;
	uint32_t sessionId = 0;
	assert(ReadPspV14GfxResponse(&command, &responseStatus, &sessionId)
		== PspV14KmRingStatus::Ok);
	assert(responseStatus == 0x12345678);
	assert(sessionId == 0x90abcdef);
	command.bytes[1] = 0;
	assert(ReadPspV14GfxResponse(&command, &responseStatus, &sessionId)
		== PspV14KmRingStatus::InvalidSize);
	assert(ReadPspV14GfxResponse(nullptr, &responseStatus, &sessionId)
		== PspV14KmRingStatus::InvalidArgument);
	return 0;
}
