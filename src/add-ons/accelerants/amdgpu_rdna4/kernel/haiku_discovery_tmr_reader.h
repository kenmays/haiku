/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku implementation of AMD discovery TMR read/mapping operations.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_READER_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_READER_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "discovery_acquire.h"
#include "haiku_discovery_tmr.h"
#include "haiku_vram_index_io.h"

namespace amdgpu_rdna4 {

class HaikuTmrReservationOps {
public:
	virtual ~HaikuTmrReservationOps() {}
	virtual bool ReserveTmr(const DiscoveryTmrLocation& location) = 0;
	virtual bool ReleaseTmr(const DiscoveryTmrLocation& location) = 0;
};

class HaikuDiscoveryTmrReader : public DiscoveryTmrReader {
public:
	HaikuDiscoveryTmrReader(volatile uint8_t* mmioBase, size_t mmioSize,
		HaikuTmrReservationOps* reservationOps);
	~HaikuDiscoveryTmrReader();

	bool IsValid() const;
	HaikuVramIndexRegisterIo& VramIo();

	bool ReserveTmr(const DiscoveryTmrLocation& location);
	bool ReleaseTmr(const DiscoveryTmrLocation& location);
	bool ReadVram(uint64_t offset, uint8_t* destination, size_t size);
	bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie);
	void UnmapSystemMemory(void* cookie, const uint8_t* address, size_t size);

private:
	HaikuVramIndexRegisterIo fVramIo;
	HaikuSystemMemoryTmrReader fSystemMemoryReader;
	HaikuTmrReservationOps* fReservationOps;
	DiscoveryTmrLocation fReservedLocation;
	bool fReserved;
};

} // namespace amdgpu_rdna4

#endif
