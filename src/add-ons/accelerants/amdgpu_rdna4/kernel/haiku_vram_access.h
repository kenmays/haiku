/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * CPU-accessible VRAM range interface over the shared MM_INDEX lock.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_ACCESS_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_ACCESS_H

#include <SupportDefs.h>

#include "haiku_vram_index_io.h"
#include "haiku_vram_reservation.h"

namespace amdgpu_rdna4 {

class HaikuDcn401VramAccess {
public:
	// Pass the same HaikuVramIndexRegisterIo instance used by the discovery
	// TMR reader for this BAR. MM_INDEX/MM_DATA is a shared indirect window;
	// separate semaphore instances would permit register-index races.
	HaikuDcn401VramAccess(HaikuVramIndexRegisterIo& registerIo,
		HaikuDcn401VramReservationOps& allocator);

	bool IsValid() const;
	uint64_t TotalSize() const;
	status_t Read(uint64_t offset, void* destination, size_t size);
	status_t Write(uint64_t offset, const void* source, size_t size);
	status_t Allocate(uint64_t size, uint64_t alignment, uint64_t* offset);
	status_t Free(uint64_t offset, uint64_t size);
	bool IsRangeReserved(uint64_t offset, uint64_t size);

private:
	HaikuVramIndexRegisterIo& fRegisterIo;
	HaikuDcn401VramReservationOps& fAllocator;
};

} // namespace amdgpu_rdna4

#endif
