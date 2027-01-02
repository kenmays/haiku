/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Validates that a physical range is covered by EFI memory descriptors which
 * are reserved from general-purpose system memory allocation.
 */
#ifndef _KERNEL_VM_FIRMWARE_RESERVED_MEMORY_H
#define _KERNEL_VM_FIRMWARE_RESERVED_MEMORY_H

#include <stdint.h>


// UEFI memory types. Keep these values independent of boot-only EFI headers.
enum {
	FIRMWARE_MEMORY_TYPE_RESERVED = 0, // EfiReservedMemoryType
	FIRMWARE_MEMORY_TYPE_ACPI_NVS = 10 // EfiACPIMemoryNVS
};

// EFI cacheability attributes. map_physical_memory() uses the normal
// write-back mapping, so reject descriptors with any other cache type.
static const uint64_t FIRMWARE_MEMORY_ATTRIBUTE_CACHE_MASK = 0x1f;
static const uint64_t FIRMWARE_MEMORY_ATTRIBUTE_WB = 0x8;


struct firmware_reserved_memory_range {
	uint32_t type;
	uint64_t physicalStart;
	uint64_t size;
	uint64_t attributes;
};


static inline bool
IsFirmwareReservedPhysicalRange(
	const firmware_reserved_memory_range* ranges, uint32_t rangeCount,
	bool mapComplete, uint64_t physicalAddress, uint64_t size,
	uint64_t pageSize)
{
	if (!mapComplete || ranges == nullptr || rangeCount == 0 || size == 0
		|| pageSize == 0 || (pageSize & (pageSize - 1)) != 0
		|| physicalAddress > UINT64_MAX - size) {
		return false;
	}

	const uint64_t pageMask = pageSize - 1;
	const uint64_t start = physicalAddress & ~pageMask;
	const uint64_t unalignedEnd = physicalAddress + size;
	if (unalignedEnd > UINT64_MAX - pageMask)
		return false;
	const uint64_t end = (unalignedEnd + pageMask) & ~pageMask;
	if (end <= start)
		return false;

	// The EFI map is validated by the bootloader, but recheck every copied
	// descriptor before trusting it from a kernel driver.
	for (uint32_t i = 0; i < rangeCount; i++) {
		if (ranges[i].size == 0
			|| (ranges[i].physicalStart & pageMask) != 0
			|| (ranges[i].size & pageMask) != 0
			|| ranges[i].physicalStart > UINT64_MAX - ranges[i].size) {
			return false;
		}

		const uint64_t rangeEnd = ranges[i].physicalStart + ranges[i].size;
		for (uint32_t j = i + 1; j < rangeCount; j++) {
			if (ranges[j].size == 0
				|| (ranges[j].physicalStart & pageMask) != 0
				|| (ranges[j].size & pageMask) != 0
				|| ranges[j].physicalStart > UINT64_MAX - ranges[j].size) {
				return false;
			}
			const uint64_t otherEnd
				= ranges[j].physicalStart + ranges[j].size;
			if (ranges[i].physicalStart < otherEnd
				&& ranges[j].physicalStart < rangeEnd) {
				return false;
			}
		}
	}

	uint64_t cursor = start;
	while (cursor < end) {
		const firmware_reserved_memory_range* covering = nullptr;
		uint64_t coveringEnd = 0;
		for (uint32_t i = 0; i < rangeCount; i++) {
			const firmware_reserved_memory_range& range = ranges[i];
			const uint64_t rangeEnd = range.physicalStart + range.size;
			if (range.physicalStart <= cursor && cursor < rangeEnd) {
				// Overlapping descriptors make ownership ambiguous.
				if (covering != nullptr)
					return false;
				covering = &range;
				coveringEnd = rangeEnd;
			}
		}

		if (covering == nullptr
			|| (covering->type != FIRMWARE_MEMORY_TYPE_RESERVED
				&& covering->type != FIRMWARE_MEMORY_TYPE_ACPI_NVS)
			|| (covering->attributes & FIRMWARE_MEMORY_ATTRIBUTE_CACHE_MASK)
				!= FIRMWARE_MEMORY_ATTRIBUTE_WB) {
			return false;
		}
		cursor = coveringEnd < end ? coveringEnd : end;
	}

	return true;
}

#endif // _KERNEL_VM_FIRMWARE_RESERVED_MEMORY_H
