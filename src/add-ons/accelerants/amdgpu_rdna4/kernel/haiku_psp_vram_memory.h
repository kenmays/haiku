/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * PSP VRAM-only memory provider backed by the existing MM_INDEX access path.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_PSP_VRAM_MEMORY_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_PSP_VRAM_MEMORY_H

#include <KernelExport.h>

#include "haiku_vram_access.h"
#include "psp_device_memory.h"

namespace amdgpu_rdna4 {

class HaikuPspVramMemoryProvider {
public:
	// vramMcBase must be the MMHUB/GMC framebuffer base address, not the
	// BAR aperture base. The provider adds allocator-relative offsets to it.
	// This provider must outlive every PspV14DeviceMemory allocated through it.
	HaikuPspVramMemoryProvider(HaikuDcn401VramAccess& vramAccess,
		uint64_t vramMcBase);
	~HaikuPspVramMemoryProvider();

	bool IsValid() const;
	int32 OutstandingAllocations();
	amd::rdna4::PspV14MemoryProvider GetProvider();

private:
	HaikuPspVramMemoryProvider(const HaikuPspVramMemoryProvider&);
	HaikuPspVramMemoryProvider& operator=(const HaikuPspVramMemoryProvider&);

	struct Allocation;

	static bool Allocate(void* context, uint64_t size, uint64_t alignment,
		uint32_t allowedDomains,
		amd::rdna4::PspV14MemoryAllocation* allocation);
	static void Release(void* context,
		amd::rdna4::PspV14MemoryAllocation* allocation);
	static bool SyncForDevice(void* context,
		const amd::rdna4::PspV14MemoryAllocation* allocation,
		uint64_t offset, uint64_t size);
	static bool SyncForCpu(void* context,
		const amd::rdna4::PspV14MemoryAllocation* allocation,
		uint64_t offset, uint64_t size);

	HaikuDcn401VramAccess& fVramAccess;
	uint64_t fVramMcBase;
	int32 fOutstandingAllocations;
	sem_id fLock;
};

} // namespace amdgpu_rdna4

#endif
