#include <vm/firmware_reserved_memory.h>

#include <assert.h>
#include <stdint.h>

static const uint64_t kPageSize = 4096;


int
main()
{
	firmware_reserved_memory_range ranges[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x100000, 0x20000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x120000, 0x10000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB},
		{7, 0x130000, 0x10000, FIRMWARE_MEMORY_ATTRIBUTE_WB},
			// MMIO is not system RAM.
		{9, 0x140000, 0x10000, FIRMWARE_MEMORY_ATTRIBUTE_WB}
			// ACPI reclaim is not accepted.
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
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x200000, 0x1000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x201000, 0x1000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB}
	};
	assert(IsFirmwareReservedPhysicalRange(adjacent, 2, true,
		0x200000, 0x2000, kPageSize));

	firmware_reserved_memory_range overlap[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x300000, 0x2000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x301000, 0x1000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB}
	};
	assert(!IsFirmwareReservedPhysicalRange(overlap, 2, true,
		0x300000, 0x1000, kPageSize));

	firmware_reserved_memory_range malformed[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, UINT64_MAX - 0xfff, 0x2000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB}
	};
	assert(!IsFirmwareReservedPhysicalRange(malformed, 1, true,
		0x100000, 0x1000, kPageSize));

	firmware_reserved_memory_range unalignedDescriptor[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x400001, 0x1fff,
			FIRMWARE_MEMORY_ATTRIBUTE_WB}
	};
	assert(!IsFirmwareReservedPhysicalRange(unalignedDescriptor, 1, true,
		0x400000, 0x1000, kPageSize));


	// A reserved type is not enough: the mapping adapter uses write-back
	// memory, so a descriptor with UC/WC/WT/UCE attributes must be rejected.
	firmware_reserved_memory_range nonWriteBack[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x500000, 0x1000, 0x1},
		{FIRMWARE_MEMORY_TYPE_ACPI_NVS, 0x501000, 0x1000, 0}
	};
	assert(!IsFirmwareReservedPhysicalRange(nonWriteBack, 1, true,
		0x500000, 0x1000, kPageSize));
	assert(!IsFirmwareReservedPhysicalRange(nonWriteBack + 1, 1, true,
		0x501000, 0x1000, kPageSize));

	firmware_reserved_memory_range writeBack[] = {
		{FIRMWARE_MEMORY_TYPE_RESERVED, 0x600000, 0x1000,
			FIRMWARE_MEMORY_ATTRIBUTE_WB | (1ULL << 63)}
	};
	assert(IsFirmwareReservedPhysicalRange(writeBack, 1, true,
		0x600000, 0x1000, kPageSize));

	return 0;
}
