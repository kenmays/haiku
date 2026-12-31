#include "haiku_vram_access.h"

namespace amdgpu_rdna4 {

namespace {

status_t
ToHaikuVramAccessStatus(VramMmIndexStatus status)
{
	switch (status) {
		case VramMmIndexStatus::Ok:
			return B_OK;
		case VramMmIndexStatus::LockFailed:
			return B_BUSY;
		case VramMmIndexStatus::InvalidArgument:
		case VramMmIndexStatus::UnalignedRange:
		case VramMmIndexStatus::AddressOverflow:
			return B_BAD_VALUE;
		case VramMmIndexStatus::RegisterAccessFailed:
			return B_ERROR;
	}
	return B_ERROR;
}

} // anonymous namespace


HaikuDcn401VramAccess::HaikuDcn401VramAccess(
	HaikuVramIndexRegisterIo& registerIo,
	HaikuDcn401VramReservationOps& allocator)
	:
	fRegisterIo(registerIo),
	fAllocator(allocator)
{
}


bool
HaikuDcn401VramAccess::IsValid() const
{
	return fRegisterIo.IsValid() && fAllocator.IsInitialized()
		&& fAllocator.TotalSize() != 0;
}


uint64_t
HaikuDcn401VramAccess::TotalSize() const
{
	return fAllocator.TotalSize();
}


status_t
HaikuDcn401VramAccess::Read(uint64_t offset, void* destination, size_t size)
{
	if (!IsValid())
		return B_NOT_ALLOWED;
	const uint64_t totalSize = fAllocator.TotalSize();
	if (size == 0 || offset > totalSize || size > totalSize - offset)
		return B_BAD_VALUE;
	status_t pinStatus = fAllocator.PinAllocatedRange(offset, size);
	if (pinStatus != B_OK)
		return pinStatus;
	status_t accessStatus = ToHaikuVramAccessStatus(ReadVramViaMmIndex(
		fRegisterIo, offset, destination, size));
	status_t unpinStatus = fAllocator.UnpinAllocatedRange(offset, size);
	return unpinStatus != B_OK ? B_ERROR : accessStatus;
}


status_t
HaikuDcn401VramAccess::Write(uint64_t offset, const void* source, size_t size)
{
	if (!IsValid())
		return B_NOT_ALLOWED;
	const uint64_t totalSize = fAllocator.TotalSize();
	if (size == 0 || offset > totalSize || size > totalSize - offset)
		return B_BAD_VALUE;
	status_t pinStatus = fAllocator.PinAllocatedRange(offset, size);
	if (pinStatus != B_OK)
		return pinStatus;
	status_t accessStatus = ToHaikuVramAccessStatus(WriteVramViaMmIndex(
		fRegisterIo, offset, source, size));
	status_t unpinStatus = fAllocator.UnpinAllocatedRange(offset, size);
	return unpinStatus != B_OK ? B_ERROR : accessStatus;
}


status_t
HaikuDcn401VramAccess::Allocate(uint64_t size, uint64_t alignment,
	uint64_t* offset)
{
	if (!IsValid())
		return B_NOT_ALLOWED;
	return fAllocator.Allocate(size, alignment, offset);
}


status_t
HaikuDcn401VramAccess::Free(uint64_t offset, uint64_t size)
{
	if (!IsValid())
		return B_NOT_ALLOWED;
	return fAllocator.Free(offset, size);
}


bool
HaikuDcn401VramAccess::IsRangeReserved(uint64_t offset, uint64_t size)
{
	return IsValid() && fAllocator.IsRangeReserved(offset, size);
}

} // namespace amdgpu_rdna4
