/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_dma_staging.h"
#include "psp_bootloader.h"

#include <KernelExport.h>
#include <OS.h>

#include <cstring>

namespace amd::rdna4 {
namespace {

constexpr phys_addr_t kPspDmaAlignment = 0x100000;

bool
AddOverflows(phys_addr_t base, size_t size)
{
	return size > static_cast<uint64_t>(~static_cast<phys_addr_t>(0) - base);
}

} // namespace


status_t
CreatePspDmaStagingBuffer(pci_module_info* pci, PspDmaStagingBuffer* buffer)
{
	if (pci == nullptr || pci->ram_address == nullptr || buffer == nullptr)
		return B_BAD_VALUE;

	*buffer = {};
	buffer->area = B_BAD_AREA_ID;

	void* allocation = nullptr;
	area_id area = create_area("amdgpu_rdna4 PSP DMA staging", &allocation,
		B_ANY_KERNEL_ADDRESS, kPspV14DmaAllocationSize,
		B_32_BIT_CONTIGUOUS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (area < B_OK)
		return area;

	physical_entry entry = {};
	status_t status = get_memory_map(allocation, kPspV14DmaAllocationSize,
		&entry, 1);
	if (status != B_OK || entry.size < kPspV14DmaAllocationSize) {
		delete_area(area);
		return status != B_OK ? status : B_BAD_DATA;
	}

	const phys_addr_t physicalBase = entry.address;
	if (AddOverflows(physicalBase, kPspV14DmaAllocationSize)) {
		delete_area(area);
		return B_BAD_DATA;
	}

	const phys_addr_t busBase = pci->ram_address(physicalBase);
	if (busBase == 0 || AddOverflows(busBase, kPspV14DmaAllocationSize)) {
		delete_area(area);
		return B_BAD_DATA;
	}

	if (busBase > static_cast<phys_addr_t>(~static_cast<phys_addr_t>(0))
			- (kPspDmaAlignment - 1)) {
		delete_area(area);
		return B_BAD_DATA;
	}
	const phys_addr_t alignedBus = (busBase + kPspDmaAlignment - 1)
		& ~(kPspDmaAlignment - 1);
	if (alignedBus < busBase) {
		delete_area(area);
		return B_BAD_DATA;
	}
	const size_t offset = static_cast<size_t>(alignedBus - busBase);
	if (offset > kPspV14DmaAllocationSize
		|| kPspV14StagingBufferSize > kPspV14DmaAllocationSize - offset) {
		delete_area(area);
		return B_NO_MEMORY;
	}

	const phys_addr_t alignedPhysical = physicalBase + offset;
	const phys_addr_t verifiedBus = pci->ram_address(alignedPhysical);
	if (verifiedBus != alignedBus
		|| (verifiedBus & (kPspDmaAlignment - 1)) != 0
		|| (verifiedBus >> 20) > UINT32_MAX) {
		delete_area(area);
		return B_NOT_SUPPORTED;
	}

	buffer->area = area;
	buffer->allocationBase = allocation;
	buffer->cpuAddress = static_cast<uint8_t*>(allocation) + offset;
	buffer->physicalAddress = alignedPhysical;
	buffer->gpuAddress = verifiedBus;
	buffer->allocationSize = kPspV14DmaAllocationSize;
	buffer->stagingSize = kPspV14StagingBufferSize;
	return B_OK;
}


void
DestroyPspDmaStagingBuffer(PspDmaStagingBuffer* buffer)
{
	if (buffer == nullptr)
		return;
	if (buffer->area >= B_OK)
		delete_area(buffer->area);
	*buffer = {};
	buffer->area = B_BAD_AREA_ID;
}


bool
ClearPspDmaStagingBuffer(PspDmaStagingBuffer* buffer)
{
	if (buffer == nullptr || buffer->cpuAddress == nullptr
		|| buffer->stagingSize != kPspV14StagingBufferSize)
		return false;
	std::memset(buffer->cpuAddress, 0, buffer->stagingSize);
	return true;
}


bool
CopyPspDmaStagingBuffer(PspDmaStagingBuffer* buffer, const uint8_t* data,
	uint32_t size)
{
	if (buffer == nullptr || buffer->cpuAddress == nullptr || data == nullptr
		|| size == 0 || size > buffer->stagingSize)
		return false;
	std::memcpy(buffer->cpuAddress, data, size);
	return true;
}


bool
SyncPspDmaStagingBufferForDevice(PspDmaStagingBuffer* buffer)
{
	if (buffer == nullptr || buffer->cpuAddress == nullptr
		|| buffer->stagingSize != kPspV14StagingBufferSize)
		return false;

	// RDNA4 is attached over coherent PCIe on the supported x86_64 target.
	// This orders CPU stores before the PSP mailbox doorbell; it is not a
	// substitute for cache maintenance on a non-coherent architecture.
	memory_write_barrier();
	return true;
}

bool
PspDmaStagingClearCallback(void* context)
{
	return ClearPspDmaStagingBuffer(
		static_cast<PspDmaStagingBuffer*>(context));
}


bool
PspDmaStagingCopyCallback(void* context, const uint8_t* data, uint32_t size)
{
	return CopyPspDmaStagingBuffer(
		static_cast<PspDmaStagingBuffer*>(context), data, size);
}


bool
PspDmaStagingSyncCallback(void* context)
{
	return SyncPspDmaStagingBufferForDevice(
		static_cast<PspDmaStagingBuffer*>(context));
}

} // namespace amd::rdna4
