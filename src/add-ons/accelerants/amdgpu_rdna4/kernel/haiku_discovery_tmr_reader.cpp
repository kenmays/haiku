#include "haiku_discovery_tmr_reader.h"

#include <limits.h>

namespace amdgpu_rdna4 {

HaikuDiscoveryTmrReader::HaikuDiscoveryTmrReader(volatile uint8_t* mmioBase,
	size_t mmioSize, HaikuTmrReservationOps* reservationOps)
	:
	fVramIo(mmioBase, mmioSize),
	fReservationOps(reservationOps),
	fReservedLocation(),
	fReserved(false)
{
}


HaikuDiscoveryTmrReader::~HaikuDiscoveryTmrReader()
{
	if (fReserved && fReservationOps != nullptr)
		fReservationOps->ReleaseTmr(fReservedLocation);
}


bool
HaikuDiscoveryTmrReader::IsValid() const
{
	return fVramIo.IsValid();
}


bool
HaikuDiscoveryTmrReader::ReserveTmr(const DiscoveryTmrLocation& location)
{
	if (fReserved || fReservationOps == nullptr
		|| !fReservationOps->ReserveTmr(location)) {
		return false;
	}
	fReservedLocation = location;
	fReserved = true;
	return true;
}


void
HaikuDiscoveryTmrReader::ReleaseTmr(const DiscoveryTmrLocation&)
{
	if (!fReserved)
		return;
	if (fReservationOps != nullptr)
		fReservationOps->ReleaseTmr(fReservedLocation);
	fReserved = false;
	fReservedLocation = {};
}


bool
HaikuDiscoveryTmrReader::ReadVram(uint64_t offset, uint8_t* destination,
	size_t size)
{
	return IsValid()
		&& ReadVramViaMmIndex(fVramIo, offset, destination, size)
			== VramReadStatus::Ok;
}


bool
HaikuDiscoveryTmrReader::MapSystemMemory(uint64_t physicalAddress,
	size_t size, const uint8_t** address, void** cookie)
{
	if (address == nullptr || cookie == nullptr || size == 0
		|| (uint64_t)size > UINT64_MAX - physicalAddress) {
		return false;
	}
	*address = nullptr;
	*cookie = nullptr;

	const uint64_t pageMask = (uint64_t)B_PAGE_SIZE - 1;
	const uint64_t pageBase = physicalAddress & ~pageMask;
	const uint64_t pageOffset = physicalAddress - pageBase;
	const uint64_t requestedSize = pageOffset + size;
	if (requestedSize > UINT64_MAX - pageMask)
		return false;
	const uint64_t mapSize = (requestedSize + pageMask) & ~pageMask;
	if (mapSize > SIZE_MAX)
		return false;

	void* baseAddress = nullptr;
	area_id area = map_physical_memory("amdgpu_rdna4 discovery TMR",
		(phys_addr_t)pageBase, (size_t)mapSize, B_ANY_KERNEL_BLOCK_ADDRESS,
		B_KERNEL_READ_AREA, &baseAddress);
	if (area < B_OK)
		return false;
	if (baseAddress == nullptr) {
		delete_area(area);
		return false;
	}

	*address = (const uint8_t*)baseAddress + pageOffset;
	*cookie = (void*)((intptr_t)area + 1);
	return true;
}


void
HaikuDiscoveryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t*, size_t)
{
	if (cookie == nullptr)
		return;
	const intptr_t encodedArea = (intptr_t)cookie;
	if (encodedArea <= 0)
		return;
	delete_area((area_id)(encodedArea - 1));
}

} // namespace amdgpu_rdna4
