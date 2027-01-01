#include "../kernel/atom_gpio_pin_lut.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

static void
WriteLe16(uint8_t* data, uint16_t value)
{
	data[0] = (uint8_t)value;
	data[1] = (uint8_t)(value >> 8);
}

static void
WriteLe32(uint8_t* data, uint32_t value)
{
	data[0] = (uint8_t)value;
	data[1] = (uint8_t)(value >> 8);
	data[2] = (uint8_t)(value >> 16);
	data[3] = (uint8_t)(value >> 24);
}

int
main()
{
	uint8_t bios[64] = {};
	AtomGpioPinLut lut = {};

	// GPIO pin LUT v2.1 with two 8-byte assignments.
	WriteLe16(bios + 8, 20);
	bios[10] = 2;
	bios[11] = 1;
	WriteLe32(bios + 12, 0x12345678);
	bios[16] = 3;
	bios[17] = 7;
	bios[18] = 0x92;
	WriteLe32(bios + 20, 0x87654321);
	bios[24] = 9;
	bios[25] = 11;
	bios[26] = 0x92;

	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::Ok);
	assert(lut.tableSize == 20);
	assert(lut.tableMajorVersion == 2 && lut.tableMinorVersion == 1);
	assert(lut.assignmentCount == 2);
	assert(lut.assignments[0].dataARegIndex == 0x12345678);
	assert(lut.assignments[0].gpioBitshift == 3);
	assert(lut.assignments[0].gpioMaskBitshift == 7);
	assert(lut.assignments[0].gpioId == 0x92);

	AtomGpioPinAssignment assignment = {};
	// I2C hardware-capable IDs and HPD GPIO IDs are looked up as raw
	// one-byte identifiers in the same GPIO pin LUT.
	assert(FindAtomGpioPinAssignment(lut, 0x92, &assignment)
		== AtomGpioPinLookupStatus::Ok);
	assert(assignment.dataARegIndex == 0x12345678);
	assert(assignment.gpioBitshift == 3);
	assert(FindAtomGpioPinAssignment(lut, 0x06, &assignment)
		== AtomGpioPinLookupStatus::Ok);
	assert(assignment.dataARegIndex == 0x87654321);
	assert(FindAtomGpioPinAssignment(lut, 0x55, &assignment)
		== AtomGpioPinLookupStatus::NotFound);

	lut.assignments[1].gpioId = 0x92;
	assert(FindAtomGpioPinAssignment(lut, 0x06, &assignment)
		== AtomGpioPinLookupStatus::AmbiguousId);
	assert(FindAtomGpioPinAssignment(lut, 0x06, nullptr)
		== AtomGpioPinLookupStatus::InvalidArgument);

	assert(ParseAtomGpioPinLutV2_1(nullptr, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::InvalidArgument);
	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), sizeof(bios) - 2,
		&lut) == AtomGpioPinLutStatus::TruncatedHeader);

	bios[11] = 2;
	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::UnsupportedTableVersion);
	bios[11] = 1;

	// The assignment area must consist of complete 8-byte records.
	WriteLe16(bios + 8, 19);
	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::InvalidAssignmentArray);
	WriteLe16(bios + 8, 20);

	// Out-of-range bit shifts are rejected.
	bios[16] = 32;
	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::InvalidAssignment);

	// Duplicate GPIO IDs fail lookup rather than choosing table order.
	bios[16] = 3;
	bios[26] = 0x06;
	assert(ParseAtomGpioPinLutV2_1(bios, sizeof(bios), 8, &lut)
		== AtomGpioPinLutStatus::Ok);
	assert(FindAtomGpioPinAssignment(lut, 0x06, &assignment)
		== AtomGpioPinLookupStatus::AmbiguousId);

	return 0;
}
