#include "atom_gpio_pin_lut.h"

namespace amdgpu_rdna4 {

namespace {

static uint16_t
ReadLe16(const uint8_t* data)
{
	return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t
ReadLe32(const uint8_t* data)
{
	return (uint32_t)data[0] | ((uint32_t)data[1] << 8)
		| ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static bool
RangeIsValid(size_t offset, size_t length, size_t limit)
{
	return offset <= limit && length <= limit - offset;
}

} // anonymous namespace


AtomGpioPinLutStatus
ParseAtomGpioPinLutV2_1(const uint8_t* biosImage, size_t biosSize,
	size_t tableOffset, AtomGpioPinLut* result)
{
	if (biosImage == nullptr || result == nullptr)
		return AtomGpioPinLutStatus::InvalidArgument;
	if (!RangeIsValid(tableOffset, kAtomGpioPinLutHeaderSize, biosSize))
		return AtomGpioPinLutStatus::TruncatedHeader;

	const uint8_t* table = biosImage + tableOffset;
	const size_t tableSize = ReadLe16(table);
	const uint8_t majorVersion = table[2] & 0x3f;
	const uint8_t minorVersion = table[3] & 0x3f;
	if (tableSize < kAtomGpioPinLutHeaderSize
		|| !RangeIsValid(tableOffset, tableSize, biosSize)) {
		return AtomGpioPinLutStatus::InvalidTableSize;
	}
	if (majorVersion != 2 || minorVersion != 1)
		return AtomGpioPinLutStatus::UnsupportedTableVersion;

	const size_t assignmentBytes = tableSize - kAtomGpioPinLutHeaderSize;
	if (assignmentBytes % kAtomGpioPinAssignmentSize != 0)
		return AtomGpioPinLutStatus::InvalidAssignmentArray;
	const size_t assignmentCount = assignmentBytes
		/ kAtomGpioPinAssignmentSize;
	if (assignmentCount > kAtomGpioPinLutMaxAssignments)
		return AtomGpioPinLutStatus::TooManyAssignments;

	AtomGpioPinLut parsed = {};
	parsed.tableSize = (uint16_t)tableSize;
	parsed.tableMajorVersion = majorVersion;
	parsed.tableMinorVersion = minorVersion;
	parsed.assignmentCount = assignmentCount;

	for (size_t i = 0; i < assignmentCount; ++i) {
		const uint8_t* record = table + kAtomGpioPinLutHeaderSize
			+ i * kAtomGpioPinAssignmentSize;
		AtomGpioPinAssignment& assignment = parsed.assignments[i];
		assignment.dataARegIndex = ReadLe32(record);
		assignment.gpioBitshift = record[4];
		assignment.gpioMaskBitshift = record[5];
		assignment.gpioId = record[6];
		if (assignment.gpioBitshift >= 32
			|| assignment.gpioMaskBitshift >= 32) {
			return AtomGpioPinLutStatus::InvalidAssignment;
		}
	}

	*result = parsed;
	return AtomGpioPinLutStatus::Ok;
}


AtomGpioPinLookupStatus
FindAtomGpioPinAssignment(const AtomGpioPinLut& lut, uint8_t gpioId,
	AtomGpioPinAssignment* result)
{
	if (result == nullptr || lut.assignmentCount
		> kAtomGpioPinLutMaxAssignments) {
		return AtomGpioPinLookupStatus::InvalidArgument;
	}

	const AtomGpioPinAssignment* match = nullptr;
	for (size_t i = 0; i < lut.assignmentCount; ++i) {
		if (lut.assignments[i].gpioId != gpioId)
			continue;
		if (match != nullptr)
			return AtomGpioPinLookupStatus::AmbiguousId;
		match = &lut.assignments[i];
	}
	if (match == nullptr)
		return AtomGpioPinLookupStatus::NotFound;
	*result = *match;
	return AtomGpioPinLookupStatus::Ok;
}

} // namespace amdgpu_rdna4
