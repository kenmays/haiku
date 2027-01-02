#include "../kernel/tmr_reservation.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	HaikuTmrReservationRegistry registry;
	DiscoveryTmrLocation location = {};
	location.source = DiscoveryTmrSource::VramDefault;
	location.offset = 0x100000;
	location.size = kDiscoveryTmrSize;
	location.reserveTmr = true;
	location.inSystemMemory = false;

	assert(!registry.IsReserved());
	assert(registry.ReserveTmr(location));
	assert(registry.IsReserved());
	DiscoveryTmrLocation saved = {};
	assert(registry.GetReservedLocation(&saved));
	assert(saved.source == location.source);
	assert(saved.offset == location.offset && saved.size == location.size);

	// Only the exact retained range may release the reservation.
	DiscoveryTmrLocation wrong = location;
	wrong.offset += 4;
	assert(!registry.ReleaseTmr(wrong));
	assert(registry.IsReserved());
	assert(registry.ReleaseTmr(location));
	assert(!registry.IsReserved());
	assert(!registry.GetReservedLocation(&saved));

	// A released range may be reserved again.
	assert(registry.ReserveTmr(location));
	assert(registry.IsReserved());
	assert(registry.ReleaseTmr(location));
	assert(!registry.IsReserved());
	location.reserveTmr = false;
	assert(!registry.ReserveTmr(location));
	location.reserveTmr = true;
	location.inSystemMemory = true;
	assert(!registry.ReserveTmr(location));
	location.inSystemMemory = false;
	location.size = 0;
	assert(!registry.ReserveTmr(location));
	location.size = kDiscoveryTmrSize;
	location.offset = UINT64_MAX - location.size + 1;
	assert(!registry.ReserveTmr(location));

	return 0;
}
