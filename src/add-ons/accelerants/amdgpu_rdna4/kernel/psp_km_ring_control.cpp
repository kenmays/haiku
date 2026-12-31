/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_km_ring_control.h"

#include "psp_km_ring.h"

namespace amd::rdna4 {
namespace {

bool
IsValidIo(const PspV14KmRingControlIo& io)
{
	return io.readRegister != nullptr && io.writeRegister != nullptr
		&& io.delayMilliseconds != nullptr;
}


PspV14KmRingControlStatus
WaitForMask(const PspV14KmRingControlIo& io, PspV14KmRingRegister reg,
	uint32_t mask, uint32_t timeoutMs)
{
	for (uint32_t elapsed = 0; elapsed < timeoutMs; ++elapsed) {
		uint32_t value = 0;
		if (!io.readRegister(io.context, reg, &value))
			return PspV14KmRingControlStatus::IoError;
		if ((value & mask) == mask)
			return PspV14KmRingControlStatus::Ok;
		io.delayMilliseconds(io.context, 1);
	}
	return PspV14KmRingControlStatus::Timeout;
}

} // namespace


PspV14KmRingControlStatus
CreatePspV14KmRing(uint64_t ringGpuAddress, uint32_t ringSizeBytes,
	uint32_t timeoutMs, const PspV14KmRingControlIo& io)
{
	if (!IsValidIo(io) || timeoutMs == 0)
		return PspV14KmRingControlStatus::InvalidArgument;
	if (ringSizeBytes != kPspV14KmRingSize)
		return PspV14KmRingControlStatus::InvalidSize;
	// A 4 KiB-aligned base plus a 4 KiB ring always fits in uint64_t,
	// including the highest representable aligned base address.
	if (ringGpuAddress == 0 || (ringGpuAddress & 0xfff) != 0)
		return PspV14KmRingControlStatus::InvalidAddress;

	PspV14KmRingControlStatus status = WaitForMask(io,
		PspV14KmRingRegister::C2pmsg64, kPspV14KmRingReadyMask, timeoutMs);
	if (status != PspV14KmRingControlStatus::Ok)
		return status;

	if (!io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg69,
			static_cast<uint32_t>(ringGpuAddress))
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg70,
			static_cast<uint32_t>(ringGpuAddress >> 32))
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg71,
			ringSizeBytes)
		|| !io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg64,
			kPspV14KmRingCreateCommand)) {
		return PspV14KmRingControlStatus::IoError;
	}

	// Linux PSP 14 inserts a 20 ms delay before checking the response flag.
	io.delayMilliseconds(io.context, 20);
	return WaitForMask(io, PspV14KmRingRegister::C2pmsg64,
		kPspV14KmRingReadyMask, timeoutMs);
}


PspV14KmRingControlStatus
DestroyPspV14KmRing(uint32_t timeoutMs,
	const PspV14KmRingControlIo& io)
{
	if (!IsValidIo(io) || timeoutMs == 0)
		return PspV14KmRingControlStatus::InvalidArgument;
	if (!io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg64,
			kPspV14KmRingDestroyCommand)) {
		return PspV14KmRingControlStatus::IoError;
	}
	io.delayMilliseconds(io.context, 20);
	return WaitForMask(io, PspV14KmRingRegister::C2pmsg64,
		kPspV14KmRingReadyMask, timeoutMs);
}


PspV14KmRingControlStatus
ReadPspV14KmRingWritePointer(const PspV14KmRingControlIo& io,
	uint32_t* writePointerDwords)
{
	if (io.readRegister == nullptr || writePointerDwords == nullptr)
		return PspV14KmRingControlStatus::InvalidArgument;
	uint32_t value = 0;
	if (!io.readRegister(io.context, PspV14KmRingRegister::C2pmsg67,
			&value)) {
		return PspV14KmRingControlStatus::IoError;
	}
	*writePointerDwords = value;
	return PspV14KmRingControlStatus::Ok;
}


PspV14KmRingControlStatus
WritePspV14KmRingWritePointer(const PspV14KmRingControlIo& io,
	uint32_t writePointerDwords, uint32_t ringSizeBytes)
{
	if (io.writeRegister == nullptr)
		return PspV14KmRingControlStatus::InvalidArgument;
	size_t offset = 0;
	uint32_t next = 0;
	if (GetPspV14KmRingFrameOffset(writePointerDwords, ringSizeBytes,
			&offset, &next) != PspV14KmRingStatus::Ok) {
		return PspV14KmRingControlStatus::InvalidArgument;
	}
	(void)offset;
	(void)next;
	return io.writeRegister(io.context, PspV14KmRingRegister::C2pmsg67,
		writePointerDwords) ? PspV14KmRingControlStatus::Ok
		: PspV14KmRingControlStatus::IoError;
}

} // namespace amd::rdna4
