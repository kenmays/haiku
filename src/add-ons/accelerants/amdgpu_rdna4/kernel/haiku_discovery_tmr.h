/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Read-only mapping adapter for firmware-reserved system-memory discovery
 * TMR regions (ACPI fallback or PSP-published scratch descriptor). VRAM
 * reads and VRAM TMR reservation remain platform-specific.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_TMR_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "discovery_acquire.h"

namespace amdgpu_rdna4 {

class HaikuSystemMemoryTmrReader : public DiscoveryTmrReader {
public:
	bool IsFirmwareReservedRange(uint64_t physicalAddress, size_t size) const;
	bool IsSystemMemoryRangeReserved(uint64_t physicalAddress,
		size_t size) const override;
	bool ReserveTmr(const DiscoveryTmrLocation& location);
	bool ReleaseTmr(const DiscoveryTmrLocation& location);
	bool ReadVram(uint64_t offset, uint8_t* destination, size_t size);
	bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie);
	bool UnmapSystemMemory(void* cookie, const uint8_t* address,
		size_t size);
};

} // namespace amdgpu_rdna4

#endif
