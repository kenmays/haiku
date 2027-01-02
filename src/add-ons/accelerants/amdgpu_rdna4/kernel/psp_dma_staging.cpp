/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_dma_staging.h"
#include "psp_bootloader.h"
#include "psp_dma_layout.h"

#include <KernelExport.h>
#include <OS.h>

#include <cstring>

namespace amd::rdna4 {
namespace {

constexpr phys_addr_t kPspDmaAlignment = 0x100000;
constexpr area_id kInvalidArea = -1;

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
	buffer->area = kInvalidArea;

	void* allocation = nullptr;
	area_id area = create_area("amdgpu_rdna4 PSP DMA staging", &allocation,
		B_ANY_KERNEL_ADDRESS, kPspV14DmaAllocationSize,
		B_32_BIT_CONTIGUOUS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (area < B_OK)
		return area;

	// B_32_BIT_CONTIGUOUS makes the area resident and physically
	// contiguous. Use the versioned API so the result count and overflow
	// status are explicit; the legacy get_memory_map() returns an entry
	// count and cannot be interpreted as a status_t.
	physical_entry entry = {};
	uint32 entryCount = 1;
	status_t status = get_memory_map_etc(B_CURRENT_TEAM, allocation,
		kPspV14DmaAllocationSize, &entry, &entryCount);
	if (status != B_OK || entryCount != 1
		|| entry.size < kPspV14DmaAllocationSize) {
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

	PspDmaLayout layout{};
	if (!CalculatePspDmaLayout(busBase, kPspV14DmaAllocationSize,
			kPspV14StagingBufferSize, &layout)) {
		delete_area(area);
		return B_NOT_SUPPORTED;
	}
	const size_t offset = layout.offset;

	const phys_addr_t alignedPhysical = physicalBase + offset;
	const phys_addr_t verifiedBus = pci->ram_address(alignedPhysical);
	if (verifiedBus != layout.alignedBusAddress
		|| (verifiedBus & (kPspDmaAlignment - 1)) != 0
		|| (verifiedBus >> 20) != layout.addressInMiB) {
		delete_area(area);
		return B_NOT_SUPPORTED;
	}

	buffer->area = area;
	buffer->allocationBase = allocation;
	buffer->cpuAddress = static_cast<uint8_t*>(allocation) + offset;
	buffer->physicalAddress = alignedPhysical;
	buffer->busAddress = verifiedBus;
	buffer->allocationSize = kPspV14DmaAllocationSize;
	buffer->stagingSize = kPspV14StagingBufferSize;
	return B_OK;
}


status_t
DestroyPspDmaStagingBuffer(PspDmaStagingBuffer* buffer)
{
	if (buffer == nullptr)
		return B_BAD_VALUE;
	if (buffer->area >= B_OK) {
		status_t status = delete_area(buffer->area);
		if (status != B_OK)
			return status;
	}
	*buffer = {};
	buffer->area = kInvalidArea;
	return B_OK;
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
