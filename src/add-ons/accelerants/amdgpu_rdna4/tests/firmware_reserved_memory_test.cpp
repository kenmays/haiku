#include <vm/firmware_reserved_memory.h>

#include <assert.h>
#include <stdint.h>

static const uint64_t kPageSize = 4096;


int
main()
{
	firmware_reserved_memory_range ranges[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x100000, 0x20000},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x120000, 0x10000},
		{7, 0x130000, 0x10000}, // MMIO is not system RAM.
		{9, 0x140000, 0x10000}  // ACPI reclaim is not accepted.
	};

	assert(IsFirmwareReservedPhysicalRange(ranges, 1, true,
		0x100000, 0x10000, kPageSize));
	assert(IsFirmwareReservedPhysicalRange(ranges, 2, true,
		0x11f000, 0x2000, kPageSize));
	assert(IsFirmwareReservedPhysicalRange(ranges, 2, true,
		0x120000, 0x10000, kPageSize));

	// Every byte in every page touched by the mapping must be reserved.
	assert(!IsFirmwareReservedPhysicalRange(ranges, 4, true,
		0x12fff0, 0x20, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 4, true,
		0x130000, 0x1000, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 4, true,
		0x140000, 0x1000, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 4, false,
		0x100000, 0x1000, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 0, true,
		0x100000, 0x1000, kPageSize));

	assert(IsFirmwareReservedPhysicalRange(ranges, 1, true,
		0x100001, 0x1000, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 1, true,
		0x100000, 0, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 1, true,
		UINT64_MAX - 7, 16, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(ranges, 1, true,
		0x100000, 0x1000, 3000));

	firmware_reserved_memory_range adjacent[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x200000, 0x1000},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x201000, 0x1000}
	};
	assert(IsFirmwareReservedPhysicalRange(adjacent, 2, true,
		0x200000, 0x2000, kPageSize));

	firmware_reserved_memory_range overlap[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x300000, 0x2000},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x301000, 0x1000}
	};
	assert(!IsFirmwareReservedPhysicalRange(overlap, 2, true,
		0x300000, 0x1000, kPageSize));

	firmware_reserved_memory_range malformed[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, UINT64_MAX - 0xfff, 0x2000}
	};
	assert(!IsFirmwareReservedPhysicalRange(malformed, 1, true,
		0x100000, 0x1000, kPageSize));

	firmware_reserved_memory_range unalignedDescriptor[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x400001, 0x1fff}
	};
	assert(!IsFirmwareReservedPhysicalRange(unalignedDescriptor, 1, true,
		0x400000, 0x1000, kPageSize));

	return 0;
}
