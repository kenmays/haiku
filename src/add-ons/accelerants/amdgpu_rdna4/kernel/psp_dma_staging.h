/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_DMA_STAGING_H
#define AMDGPU_RDNA4_PSP_DMA_STAGING_H

#include <PCI.h>
#include <SupportDefs.h>

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

constexpr size_t kPspV14DmaAllocationSize = 2 * 1024 * 1024;

struct PspDmaStagingBuffer {
	area_id area;
	void* allocationBase;
	uint8_t* cpuAddress;
	phys_addr_t physicalAddress;
	// PCI bus DMA address used by PSP C2PMSG36 (MiB units), not GPUVA.
	phys_addr_t busAddress;
	size_t allocationSize;
	size_t stagingSize;
};

status_t CreatePspDmaStagingBuffer(pci_module_info* pci,
	PspDmaStagingBuffer* buffer);
status_t DestroyPspDmaStagingBuffer(PspDmaStagingBuffer* buffer);
bool ClearPspDmaStagingBuffer(PspDmaStagingBuffer* buffer);
bool CopyPspDmaStagingBuffer(PspDmaStagingBuffer* buffer,
	const uint8_t* data, uint32_t size);
bool SyncPspDmaStagingBufferForDevice(PspDmaStagingBuffer* buffer);

// Adapters matching the PSP bootloader's injected callback signatures.
bool PspDmaStagingClearCallback(void* context);
bool PspDmaStagingCopyCallback(void* context, const uint8_t* data,
	uint32_t size);
bool PspDmaStagingSyncCallback(void* context);

} // namespace amd::rdna4

#endif
