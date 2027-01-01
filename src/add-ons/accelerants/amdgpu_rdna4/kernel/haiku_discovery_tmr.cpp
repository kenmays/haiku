#include "haiku_discovery_tmr.h"

#include <new>
#include <stdint.h>

// Private kernel API declared in headers/private/kernel/vm/vm_page.h.
// Keep this adapter independent of vm_page.h's generated debug headers.
extern "C" bool vm_is_firmware_reserved_range(phys_addr_t physicalAddress,
	phys_size_t size);

namespace amdgpu_rdna4 {

namespace {

struct SystemMemoryMapping {
	area_id area;
	const uint8_t* address;
	size_t requestedSize;
};

} // anonymous namespace


bool
HaikuSystemMemoryTmrReader::IsFirmwareReservedRange(uint64_t physicalAddress,
	size_t size) const
{
	if (size == 0 || physicalAddress > UINT64_MAX - size)
		return false;
	return vm_is_firmware_reserved_range((phys_addr_t)physicalAddress,
		(phys_size_t)size);
}


bool
HaikuSystemMemoryTmrReader::IsSystemMemoryRangeReserved(
	uint64_t physicalAddress, size_t size) const
{
	return IsFirmwareReservedRange(physicalAddress, size);
}


bool
HaikuSystemMemoryTmrReader::ReserveTmr(const DiscoveryTmrLocation&)
{
	// System-memory TMR regions are firmware-reserved and read-only. The
	// resolver marks them reserveTmr=false because this adapter maps, but does
	// not allocate or alter, firmware-owned physical memory. VRAM reservations
	// remain the responsibility of the GPU VRAM allocator.
	return false;
}


bool
HaikuSystemMemoryTmrReader::ReleaseTmr(const DiscoveryTmrLocation&)
{
	return false;
}


bool
HaikuSystemMemoryTmrReader::ReadVram(uint64_t, uint8_t*, size_t)
{
	// VRAM access requires the GPU's memory aperture/window programming and is
	// not equivalent to mapping the PCI register BAR.
	return false;
}


bool
HaikuSystemMemoryTmrReader::MapSystemMemory(uint64_t physicalAddress,
	size_t size, const uint8_t** address, void** cookie)
{
	if (address == nullptr || cookie == nullptr || physicalAddress == 0
		|| size == 0 || physicalAddress > UINT64_MAX - (size - 1)) {
		return false;
	}
	*address = nullptr;
	*cookie = nullptr;

	// A read-only mapping is safe only when the bootloader's complete EFI
	// memory map proves every page is firmware-reserved system memory.
	if (!IsFirmwareReservedRange(physicalAddress, size))
		return false;

	const uint64_t pageMask = (uint64_t)B_PAGE_SIZE - 1;
	const uint64_t pageBase = physicalAddress & ~pageMask;
	const size_t pageOffset = (size_t)(physicalAddress - pageBase);
	if (size > SIZE_MAX - pageOffset)
		return false;
	const size_t span = pageOffset + size;
	if (span > SIZE_MAX - (B_PAGE_SIZE - 1))
		return false;
	const size_t mappedSize = (span + B_PAGE_SIZE - 1)
		& ~(size_t)(B_PAGE_SIZE - 1);
	if (pageBase > UINT64_MAX - mappedSize)
		return false;

	SystemMemoryMapping* mapping = new(std::nothrow) SystemMemoryMapping;
	if (mapping == nullptr)
		return false;
	mapping->area = -1;
	mapping->address = nullptr;
	mapping->requestedSize = size;

	void* mappedBase = nullptr;
	area_id area = map_physical_memory("amdgpu_rdna4 system-memory discovery TMR",
		(phys_addr_t)pageBase, mappedSize,
		B_ANY_KERNEL_BLOCK_ADDRESS | B_WRITE_BACK_MEMORY,
		B_KERNEL_READ_AREA, &mappedBase);
	if (area < B_OK) {
		delete mapping;
		return false;
	}

	// Keep a cookie even for the anomalous successful-area/null-address case:
	// the caller can then retry delete_area() if cleanup initially fails.
	mapping->area = area;
	if (mappedBase == nullptr) {
		*cookie = mapping;
		return false;
	}
	mapping->address = (const uint8_t*)mappedBase + pageOffset;
	*address = mapping->address;
	*cookie = mapping;
	return true;
}


bool
HaikuSystemMemoryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t* address, size_t size)
{
	if (cookie == nullptr)
		return false;
	SystemMemoryMapping* mapping = (SystemMemoryMapping*)cookie;
	if (mapping->address != address || size > mapping->requestedSize)
		return false;

	if (mapping->area < B_OK || delete_area(mapping->area) != B_OK)
		return false;
	mapping->area = -1;
	delete mapping;
	return true;
}

} // namespace amdgpu_rdna4
