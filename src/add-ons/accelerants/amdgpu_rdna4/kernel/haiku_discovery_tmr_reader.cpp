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
	// The device owner must explicitly release and verify the reservation
	// before destroying this reader. This is a last-resort best effort only.
	if (fReserved)
		(void)ReleaseTmr(fReservedLocation);
}


bool
HaikuDiscoveryTmrReader::IsValid() const
{
	return fVramIo.IsValid();
}


bool
HaikuDiscoveryTmrReader::IsSystemMemoryRangeReserved(
	uint64_t physicalAddress, size_t size) const
{
	return fSystemMemoryReader.IsSystemMemoryRangeReserved(physicalAddress,
		size);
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


bool
HaikuDiscoveryTmrReader::ReleaseTmr(const DiscoveryTmrLocation& location)
{
	if (!fReserved || location.source != fReservedLocation.source
		|| location.offset != fReservedLocation.offset
		|| location.size != fReservedLocation.size) {
		return false;
	}
	if (fReservationOps == nullptr
		|| !fReservationOps->ReleaseTmr(fReservedLocation)) {
		return false;
	}
	fReserved = false;
	fReservedLocation = {};
	return true;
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


bool
HaikuDiscoveryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t* address, size_t size)
{
	return fSystemMemoryReader.UnmapSystemMemory(cookie, address, size);
}


} // namespace amdgpu_rdna4
