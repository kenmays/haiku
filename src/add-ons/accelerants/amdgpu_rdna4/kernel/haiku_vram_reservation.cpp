#include "haiku_vram_reservation.h"

namespace amdgpu_rdna4 {

namespace {

status_t
ToHaikuStatus(VramRangeStatus status)
{
	switch (status) {
		case VramRangeStatus::Ok:
			return B_OK;
		case VramRangeStatus::NotInitialized:
			return B_NOT_ALLOWED;
		case VramRangeStatus::OutOfMemory:
		case VramRangeStatus::TooManyRanges:
			return B_NO_MEMORY;
		case VramRangeStatus::Overlap:
		case VramRangeStatus::Pinned:
			return B_BUSY;
		case VramRangeStatus::InvalidArgument:
		case VramRangeStatus::OutOfRange:
		case VramRangeStatus::NotAllocated:
			return B_BAD_VALUE;
		case VramRangeStatus::AlreadyInitialized:
			return B_BUSY;
	}
	return B_ERROR;
}

} // anonymous namespace


HaikuDcn401VramReservationOps::HaikuDcn401VramReservationOps()
	:
	fLock(create_sem(1, "amdgpu_rdna4 VRAM allocator")),
	fAllocator(),
	fInitialized(false)
{
}


HaikuDcn401VramReservationOps::~HaikuDcn401VramReservationOps()
{
	if (fLock >= B_OK)
		delete_sem(fLock);
}


status_t
HaikuDcn401VramReservationOps::Initialize(uint64_t totalVramSize)
{
	if (fLock < B_OK)
		return B_NO_MEMORY;
	if (fInitialized)
		return B_BUSY;

	if (totalVramSize != 0) {
		VramRangeStatus status = fAllocator.Initialize(totalVramSize);
		if (status != VramRangeStatus::Ok)
			return ToHaikuStatus(status);
	}
	// A zero-VRAM system can still use the ACPI system-memory TMR path.
	// No VRAM allocations or VRAM-resident TMR reservations are possible.
	fInitialized = true;
	return B_OK;
}


bool
HaikuDcn401VramReservationOps::ReserveTmr(
	const DiscoveryTmrLocation& location)
{
	// System-memory TMRs are firmware-reserved read-only ranges and are
	// mapped by HaikuSystemMemoryTmrReader, never passed to this allocator.
	// This provider owns only the GPU VRAM address space and must not pretend
	// to reserve or manage system memory.
	if (!fInitialized || !fAllocator.IsInitialized()
		|| location.inSystemMemory || fLock < B_OK)
		return false;
	if (acquire_sem(fLock) != B_OK)
		return false;
	VramRangeStatus status = fAllocator.ReserveTmr(location.offset,
		location.size);
	release_sem(fLock);
	return status == VramRangeStatus::Ok;
}


bool
HaikuDcn401VramReservationOps::ReleaseTmr(
	const DiscoveryTmrLocation& location)
{
	if (!fInitialized || location.inSystemMemory || fLock < B_OK)
		return false;
	if (acquire_sem(fLock) != B_OK)
		return false;
	VramRangeStatus status = fAllocator.ReleaseTmr(location.offset,
		location.size);
	release_sem(fLock);
	return status == VramRangeStatus::Ok;
}


status_t
HaikuDcn401VramReservationOps::Allocate(uint64_t size, uint64_t alignment,
	uint64_t* offset)
{
	if (!fInitialized || fLock < B_OK)
		return B_NOT_ALLOWED;
	if (acquire_sem(fLock) != B_OK)
		return B_ERROR;
	VramRangeStatus status = fAllocator.Allocate(size, alignment, offset);
	release_sem(fLock);
	return ToHaikuStatus(status);
}


status_t
HaikuDcn401VramReservationOps::Free(uint64_t offset, uint64_t size)
{
	if (!fInitialized || fLock < B_OK)
		return B_NOT_ALLOWED;
	if (acquire_sem(fLock) != B_OK)
		return B_ERROR;
	VramRangeStatus status = fAllocator.Free(offset, size);
	release_sem(fLock);
	return ToHaikuStatus(status);
}



status_t
HaikuDcn401VramReservationOps::PinAllocatedRange(uint64_t offset,
	uint64_t size)
{
	if (!fInitialized || fLock < B_OK)
		return B_NOT_ALLOWED;
	if (acquire_sem(fLock) != B_OK)
		return B_ERROR;
	VramRangeStatus status = fAllocator.PinAllocatedRange(offset, size);
	release_sem(fLock);
	return ToHaikuStatus(status);
}


status_t
HaikuDcn401VramReservationOps::UnpinAllocatedRange(uint64_t offset,
	uint64_t size)
{
	if (!fInitialized || fLock < B_OK)
		return B_NOT_ALLOWED;
	if (acquire_sem(fLock) != B_OK)
		return B_ERROR;
	VramRangeStatus status = fAllocator.UnpinAllocatedRange(offset, size);
	release_sem(fLock);
	return ToHaikuStatus(status);
}


bool
HaikuDcn401VramReservationOps::IsRangeReserved(uint64_t offset,
	uint64_t size)
{
	if (!fInitialized || fLock < B_OK || acquire_sem(fLock) != B_OK)
		return false;
	bool reserved = fAllocator.IsRangeReserved(offset, size);
	release_sem(fLock);
	return reserved;
}


bool
HaikuDcn401VramReservationOps::IsAllocatedRange(uint64_t offset,
	uint64_t size)
{
	if (!fInitialized || fLock < B_OK || acquire_sem(fLock) != B_OK)
		return false;
	bool allocated = fAllocator.IsAllocatedRange(offset, size);
	release_sem(fLock);
	return allocated;
}


uint64_t
HaikuDcn401VramReservationOps::FreeSize()
{
	if (!fInitialized || fLock < B_OK || acquire_sem(fLock) != B_OK)
		return 0;
	uint64_t size = fAllocator.FreeSize();
	release_sem(fLock);
	return size;
}


uint64_t
HaikuDcn401VramReservationOps::TotalSize() const
{
	return fInitialized ? fAllocator.TotalSize() : 0;
}


bool
HaikuDcn401VramReservationOps::IsInitialized() const
{
	return fInitialized && fLock >= B_OK;
}

} // namespace amdgpu_rdna4
