/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Read-only mapping adapter for firmware-reserved ACPI discovery TMR memory.
 * VRAM reads and PSP-owned TMR reservation remain platform-specific.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "discovery_acquire.h"
#include "vram_mm_index.h"

namespace amdgpu_rdna4 {

class HaikuSystemMemoryTmrReader : public DiscoveryTmrReader {
public:
	bool ReserveTmr(const DiscoveryTmrLocation& location);
	void ReleaseTmr(const DiscoveryTmrLocation& location);
	bool ReadVram(uint64_t offset, uint8_t* destination, size_t size);
	bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie);
	void UnmapSystemMemory(void* cookie, const uint8_t* address,
		size_t size);
};

class HaikuDiscoveryTmrReader : public DiscoveryTmrReader {
public:
	explicit HaikuDiscoveryTmrReader(VramIndexRegisterIo& vramIo);

	bool ReserveTmr(const DiscoveryTmrLocation& location);
	void ReleaseTmr(const DiscoveryTmrLocation& location);
	bool ReadVram(uint64_t offset, uint8_t* destination, size_t size);
	bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie);
	void UnmapSystemMemory(void* cookie, const uint8_t* address,
		size_t size);

private:
	VramIndexRegisterIo& fVramIo;
	HaikuSystemMemoryTmrReader fSystemMemoryReader;
	bool fTmrReserved;
	DiscoveryTmrLocation fReservedLocation;
};

} // namespace amdgpu_rdna4

#endif
