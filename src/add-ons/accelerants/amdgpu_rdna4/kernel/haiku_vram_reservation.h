/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku-serialized VRAM range allocator and TMR reservation provider.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_RESERVATION_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_RESERVATION_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "haiku_discovery_tmr_reader.h"
#include "vram_allocator.h"

namespace amdgpu_rdna4 {

class HaikuDcn401VramReservationOps : public HaikuTmrReservationOps {
public:
	HaikuDcn401VramReservationOps();
	~HaikuDcn401VramReservationOps();

	status_t Initialize(uint64_t totalVramSize);
	bool ReserveTmr(const DiscoveryTmrLocation& location);
	void ReleaseTmr(const DiscoveryTmrLocation& location);

	status_t Allocate(uint64_t size, uint64_t alignment, uint64_t* offset);
	status_t Free(uint64_t offset, uint64_t size);
	bool IsRangeReserved(uint64_t offset, uint64_t size);
	uint64_t FreeSize();
	uint64_t TotalSize() const;
	bool IsInitialized() const;

private:
	HaikuDcn401VramReservationOps(const HaikuDcn401VramReservationOps&);
	HaikuDcn401VramReservationOps& operator=(
		const HaikuDcn401VramReservationOps&);

	sem_id fLock;
	VramRangeAllocator fAllocator;
	bool fInitialized;
};

} // namespace amdgpu_rdna4

#endif
