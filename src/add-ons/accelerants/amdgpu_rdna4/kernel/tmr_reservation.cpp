#include "tmr_reservation.h"

#include <stdint.h>

namespace amdgpu_rdna4 {

HaikuTmrReservationRegistry::HaikuTmrReservationRegistry()
	:
	fReserved(false),
	fLocation()
{
}


bool
HaikuTmrReservationRegistry::ReserveTmr(const DiscoveryTmrLocation& location)
{
	if (fReserved || !location.reserveTmr || location.inSystemMemory
		|| location.size == 0
		|| location.offset > UINT64_MAX - location.size) {
		return false;
	}
	fLocation = location;
	fReserved = true;
	return true;
}


bool
HaikuTmrReservationRegistry::ReleaseTmr(const DiscoveryTmrLocation& location)
{
	if (!fReserved || location.source != fLocation.source
		|| location.offset != fLocation.offset
		|| location.size != fLocation.size) {
		return false;
	}
	fLocation = {};
	fReserved = false;
	return true;
}


bool
HaikuTmrReservationRegistry::IsReserved() const
{
	return fReserved;
}


bool
HaikuTmrReservationRegistry::GetReservedLocation(
	DiscoveryTmrLocation* location) const
{
	if (!fReserved || location == nullptr)
		return false;
	*location = fLocation;
	return true;
}

} // namespace amdgpu_rdna4
