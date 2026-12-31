/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * TMR reservation interface and early per-device VRAM reservation registry.
 */
#ifndef HAIKU_AMDGPU_RDNA4_TMR_RESERVATION_H
#define HAIKU_AMDGPU_RDNA4_TMR_RESERVATION_H

#include "discovery_tmr.h"

namespace amdgpu_rdna4 {

class HaikuTmrReservationOps {
public:
	virtual ~HaikuTmrReservationOps() {}
	virtual bool ReserveTmr(const DiscoveryTmrLocation& location) = 0;
	virtual void ReleaseTmr(const DiscoveryTmrLocation& location) = 0;
};

// This registry prevents duplicate early-probe claims. It is not a general
// VRAM allocator; the eventual VRAM manager must import and exclude this range.
class HaikuTmrReservationRegistry : public HaikuTmrReservationOps {
public:
	HaikuTmrReservationRegistry();

	bool ReserveTmr(const DiscoveryTmrLocation& location);
	void ReleaseTmr(const DiscoveryTmrLocation& location);

	bool IsReserved() const;
	bool GetReservedLocation(DiscoveryTmrLocation* location) const;

private:
	bool fReserved;
	DiscoveryTmrLocation fLocation;
};

} // namespace amdgpu_rdna4

#endif
