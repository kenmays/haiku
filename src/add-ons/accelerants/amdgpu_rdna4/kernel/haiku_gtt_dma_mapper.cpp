/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "haiku_gtt_dma_mapper.h"

#include <cstring>
#include <stdint.h>

namespace amd::rdna4 {
namespace {

constexpr uint8_t kNavi48DmaAddressBits = 44;

uint64_t
TranslatePhysicalAddress(uint64_t physicalAddress, void* context)
{
	pci_module_info* pci = static_cast<pci_module_info*>(context);
	if (pci == nullptr || pci->ram_address == nullptr)
		return 0;
	return static_cast<uint64_t>(pci->ram_address(
		static_cast<phys_addr_t>(physicalAddress)));
}

} // namespace


HaikuGttDmaMapping::HaikuGttDmaMapping()
	:
	fBuffer(nullptr),
	fSize(0),
	fLockFlags(0),
	fLocked(false)
{
}


HaikuGttDmaMapping::~HaikuGttDmaMapping()
{
	if (fLocked)
		panic("amdgpu_rdna4: destroying pinned GTT DMA mapping");
}


status_t
HaikuGttDmaMapping::Map(pci_module_info* pci, void* buffer, size_t size,
	bool deviceWritesToBuffer, physical_entry* physicalEntries,
	uint32 physicalEntryCapacity, GttPhysicalSegment* physicalSegments,
	size_t physicalSegmentCapacity, GttDmaSegment* dmaSegments,
	size_t dmaSegmentCapacity, size_t* dmaSegmentCount)
{
	if (fLocked)
		return B_BUSY;
	const uintptr_t bufferAddress = reinterpret_cast<uintptr_t>(buffer);
	if (pci == nullptr || pci->ram_address == nullptr || buffer == nullptr
		|| size == 0 || (bufferAddress & (B_PAGE_SIZE - 1)) != 0
		|| size > UINTPTR_MAX - bufferAddress
		|| (size & (B_PAGE_SIZE - 1)) != 0
		|| physicalEntries == nullptr || physicalEntryCapacity == 0
		|| physicalSegments == nullptr || physicalSegmentCapacity == 0
		|| dmaSegments == nullptr || dmaSegmentCapacity == 0
		|| dmaSegmentCount == nullptr) {
		return B_BAD_VALUE;
	}

	*dmaSegmentCount = 0;
	const uint32 lockFlags = B_DMA_IO
		| (deviceWritesToBuffer ? B_READ_DEVICE : 0);
	status_t status = lock_memory(buffer, size, lockFlags);
	if (status != B_OK)
		return status;

	// Retain ownership immediately: if any later step fails and the unlock
	// itself fails, Unmap() can retry with the exact original parameters.
	fBuffer = buffer;
	fSize = size;
	fLockFlags = lockFlags;
	fLocked = true;

	uint32 entryCount = physicalEntryCapacity;
	status = get_memory_map_etc(B_CURRENT_TEAM, buffer, size,
		physicalEntries, &entryCount);
	if (status != B_OK || entryCount == 0
		|| entryCount > physicalEntryCapacity
		|| entryCount > physicalSegmentCapacity) {
		const status_t unlockStatus = Unmap();
		return unlockStatus != B_OK ? unlockStatus
			: (status != B_OK ? status : B_BAD_DATA);
	}

	for (uint32 i = 0; i < entryCount; ++i) {
		physicalSegments[i].physicalAddress =
			static_cast<uint64_t>(physicalEntries[i].address);
		physicalSegments[i].size =
			static_cast<uint64_t>(physicalEntries[i].size);
	}

	size_t translatedCount = 0;
	if (!BuildGttDmaSegments(physicalSegments, entryCount, B_PAGE_SIZE,
		 kNavi48DmaAddressBits, TranslatePhysicalAddress, pci, dmaSegments,
		 dmaSegmentCapacity, &translatedCount)
		|| !ValidateGttDmaSegments(dmaSegments, translatedCount, size,
			B_PAGE_SIZE, kNavi48DmaAddressBits, false)) {
		const status_t unlockStatus = Unmap();
		return unlockStatus != B_OK ? unlockStatus : B_NOT_SUPPORTED;
	}

	*dmaSegmentCount = translatedCount;
	return B_OK;
}


status_t
HaikuGttDmaMapping::Unmap()
{
	if (!fLocked)
		return B_OK;

	status_t status = unlock_memory(fBuffer, fSize, fLockFlags);
	if (status != B_OK)
		return status;

	fBuffer = nullptr;
	fSize = 0;
	fLockFlags = 0;
	fLocked = false;
	return B_OK;
}

} // namespace amd::rdna4
