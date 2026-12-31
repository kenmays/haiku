#include "haiku_discovery_tmr.h"

#include <new>
#include <stdint.h>

namespace amdgpu_rdna4 {

namespace {

struct SystemMemoryMapping {
	area_id area;
	const uint8_t* address;
	size_t requestedSize;
};


} // anonymous namespace


bool
HaikuSystemMemoryTmrReader::ReserveTmr(const DiscoveryTmrLocation&)
{
	// This adapter intentionally supports only the ACPI-reserved system-memory
	// fallback, whose resolver marks reserveTmr=false. PSP scratch and VRAM
	// TMR reservations require the real GPU/firmware ownership implementation.
	return false;
}


void
HaikuSystemMemoryTmrReader::ReleaseTmr(const DiscoveryTmrLocation&)
{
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
	area_id area = map_physical_memory("amdgpu_rdna4 ACPI discovery TMR",
		(phys_addr_t)pageBase, mappedSize, B_ANY_KERNEL_BLOCK_ADDRESS,
		B_KERNEL_READ_AREA, &mappedBase);
	if (area < B_OK || mappedBase == nullptr) {
		if (area >= B_OK)
			delete_area(area);
		delete mapping;
		return false;
	}

	mapping->area = area;
	mapping->address = (const uint8_t*)mappedBase + pageOffset;
	*address = mapping->address;
	*cookie = mapping;
	return true;
}


void
HaikuSystemMemoryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t* address, size_t size)
{
	if (cookie == nullptr)
		return;
	SystemMemoryMapping* mapping = (SystemMemoryMapping*)cookie;
	if (mapping->address != address || size > mapping->requestedSize)
		return;

	if (mapping->area >= B_OK)
		delete_area(mapping->area);
	delete mapping;
}


HaikuDiscoveryTmrReader::HaikuDiscoveryTmrReader(
	VramIndexRegisterIo& vramIo)
	:
	fVramIo(vramIo),
	fTmrReserved(false),
	fReservedLocation({})
{
}


bool
HaikuDiscoveryTmrReader::ReserveTmr(const DiscoveryTmrLocation& location)
{
	// The early probe path has no general VRAM allocator yet. Keep an explicit
	// per-device reservation so no second discovery operation can claim the
	// firmware-owned range; the eventual VRAM manager must import this range.
	if (!location.reserveTmr || location.inSystemMemory || location.size == 0
		|| location.offset > UINT64_MAX - location.size || fTmrReserved) {
		return false;
	}
	fReservedLocation = location;
	fTmrReserved = true;
	return true;
}


void
HaikuDiscoveryTmrReader::ReleaseTmr(const DiscoveryTmrLocation& location)
{
	if (fTmrReserved && fReservedLocation.source == location.source
		&& fReservedLocation.offset == location.offset
		&& fReservedLocation.size == location.size) {
		fReservedLocation = {};
		fTmrReserved = false;
	}
}


bool
HaikuDiscoveryTmrReader::ReadVram(uint64_t offset, uint8_t* destination,
	size_t size)
{
	return ReadVramViaMmIndex(fVramIo, offset, destination, size)
		== VramReadStatus::Ok;
}


bool
HaikuDiscoveryTmrReader::MapSystemMemory(uint64_t physicalAddress,
	size_t size, const uint8_t** address, void** cookie)
{
	return fSystemMemoryReader.MapSystemMemory(physicalAddress, size,
		address, cookie);
}


void
HaikuDiscoveryTmrReader::UnmapSystemMemory(void* cookie,
	const uint8_t* address, size_t size)
{
	fSystemMemoryReader.UnmapSystemMemory(cookie, address, size);
}


} // namespace amdgpu_rdna4
