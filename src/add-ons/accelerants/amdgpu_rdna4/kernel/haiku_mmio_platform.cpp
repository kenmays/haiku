#include "haiku_mmio_platform.h"

#include <limits.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

status_t
MapDcn401RegisterBar(const Dcn401RegisterBar& registerBar,
	area_id* mappedArea, volatile uint8_t** mmioBase)
{
	if (mappedArea == nullptr || mmioBase == nullptr)
		return B_BAD_VALUE;
	*mappedArea = -1;
	*mmioBase = nullptr;

	if (registerBar.barIndex != 5 || registerBar.physicalBase == 0
		|| registerBar.size < B_PAGE_SIZE
		|| registerBar.size > SIZE_MAX
		|| registerBar.physicalBase > UINT64_MAX - registerBar.size
		|| (registerBar.physicalBase & (B_PAGE_SIZE - 1)) != 0
		|| (registerBar.size & (B_PAGE_SIZE - 1)) != 0) {
		return B_BAD_VALUE;
	}

	void* address = nullptr;
	area_id area = map_physical_memory("amdgpu_rdna4 DCN401 BAR5",
		(phys_addr_t)registerBar.physicalBase, (size_t)registerBar.size,
		B_ANY_KERNEL_BLOCK_ADDRESS | B_UNCACHED_MEMORY,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &address);
	if (area < B_OK)
		return area;
	if (address == nullptr) {
		delete_area(area);
		return B_ERROR;
	}

	*mappedArea = area;
	*mmioBase = (volatile uint8_t*)address;
	return B_OK;
}


status_t
MapDcn401VbiosRom(uint64_t physicalBase, size_t romSize, area_id* mappedArea,
	const uint8_t** romBytes)
{
	if (mappedArea == nullptr || romBytes == nullptr)
		return B_BAD_VALUE;
	*mappedArea = -1;
	*romBytes = nullptr;

	// Never map a ROM BAR larger than 2 MiB or wrap a physical range.
	if (physicalBase == 0 || romSize < 0x200
		|| romSize > 2 * 1024 * 1024
		|| physicalBase > UINT64_MAX - romSize) {
		return B_BAD_VALUE;
	}

	const uint64_t pageMask = B_PAGE_SIZE - 1;
	const uint64_t pageOffset = physicalBase & pageMask;
	const uint64_t alignedBase = physicalBase - pageOffset;
	const uint64_t unalignedSize = pageOffset + romSize;
	if (unalignedSize > UINT64_MAX - pageMask)
		return B_BAD_VALUE;
	const uint64_t alignedSize = (unalignedSize + pageMask) & ~pageMask;
	if (alignedSize == 0 || alignedSize > SIZE_MAX)
		return B_BAD_VALUE;

	void* address = nullptr;
	area_id area = map_physical_memory("amdgpu_rdna4 VBIOS ROM",
		(phys_addr_t)alignedBase, (size_t)alignedSize,
		B_ANY_KERNEL_BLOCK_ADDRESS | B_UNCACHED_MEMORY,
		B_KERNEL_READ_AREA, &address);
	if (area < B_OK)
		return area;
	if (address == nullptr) {
		delete_area(area);
		return B_ERROR;
	}

	*mappedArea = area;
	*romBytes = (const uint8_t*)address + pageOffset;
	return B_OK;
}


status_t
UnmapDcn401VbiosRom(area_id mappedArea)
{
	if (mappedArea < B_OK)
		return B_BAD_VALUE;
	return delete_area(mappedArea);
}


status_t
UnmapDcn401RegisterBar(area_id mappedArea)
{
	if (mappedArea < B_OK)
		return B_BAD_VALUE;
	return delete_area(mappedArea);
}


HaikuDcn401AuxMmioPlatformOps::HaikuDcn401AuxMmioPlatformOps()
	:
	fLock(create_sem(1, "amdgpu_rdna4 DCN401 AUX MMIO"))
{
}


HaikuDcn401AuxMmioPlatformOps::~HaikuDcn401AuxMmioPlatformOps()
{
	if (fLock >= B_OK)
		delete_sem(fLock);
}


bool
HaikuDcn401AuxMmioPlatformOps::Lock()
{
	return fLock >= B_OK && acquire_sem(fLock) == B_OK;
}


void
HaikuDcn401AuxMmioPlatformOps::Unlock()
{
	if (fLock >= B_OK)
		release_sem(fLock);
}



bool
HaikuDcn401AuxMmioPlatformOps::IsValid() const
{
	return fLock >= B_OK;
}


void
HaikuDcn401AuxMmioPlatformOps::DelayMicroseconds(uint32_t delay)
{
	if (delay != 0)
		snooze((bigtime_t)delay);
}

} // namespace amdgpu_rdna4
