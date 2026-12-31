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


HaikuVramIndexRegisterIo&
HaikuDiscoveryTmrReader::VramIo()
{
	return fVramIo;
}


bool
HaikuDiscoveryTmrReader::ReserveTmr(const DiscoveryTmrLocation& location)
{
	if (fReserved || fReservationOps == nullptr || !location.reserveTmr
		|| location.size == 0
		|| location.offset > UINT64_MAX - location.size
		|| !fReservationOps->ReserveTmr(location)) {
		return false;
	}
	fReservedLocation = location;
	fReserved = true;
	return true;
}


void
HaikuDiscoveryTmrReader::ReleaseTmr(const DiscoveryTmrLocation& location)
{
	if (!fReserved || location.source != fReservedLocation.source
		|| location.offset != fReservedLocation.offset
		|| location.size != fReservedLocation.size) {
		return;
	}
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
	return fSystemMemoryReader.MapSystemMemory(physicalAddress, size,
		address, cookie);
}


void
HaikuDiscoveryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t* address, size_t size)
{
	fSystemMemoryReader.UnmapSystemMemory(cookie, address, size);
}


} // namespace amdgpu_rdna4
