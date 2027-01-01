/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Bounds-checked AtomBIOS GPIO pin LUT v2.1 parser.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOM_GPIO_PIN_LUT_H
#define HAIKU_AMDGPU_RDNA4_ATOM_GPIO_PIN_LUT_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const size_t kAtomGpioPinLutHeaderSize = 4;
static const size_t kAtomGpioPinAssignmentSize = 8;
static const size_t kAtomGpioPinLutMaxAssignments = 128;

struct AtomGpioPinAssignment {
	uint32_t dataARegIndex;
	uint8_t gpioBitshift;
	uint8_t gpioMaskBitshift;
	uint8_t gpioId;
};

struct AtomGpioPinLut {
	uint16_t tableSize;
	uint8_t tableMajorVersion;
	uint8_t tableMinorVersion;
	size_t assignmentCount;
	AtomGpioPinAssignment assignments[kAtomGpioPinLutMaxAssignments];
};

enum class AtomGpioPinLutStatus : uint8_t {
	Ok,
	InvalidArgument,
	TruncatedHeader,
	InvalidTableSize,
	UnsupportedTableVersion,
	InvalidAssignmentArray,
	TooManyAssignments,
	InvalidAssignment
};

enum class AtomGpioPinLookupStatus : uint8_t {
	Ok,
	InvalidArgument,
	NotFound,
	AmbiguousId
};

AtomGpioPinLutStatus ParseAtomGpioPinLutV2_1(const uint8_t* biosImage,
	size_t biosSize, size_t tableOffset, AtomGpioPinLut* result);

AtomGpioPinLookupStatus FindAtomGpioPinAssignment(
	const AtomGpioPinLut& lut, uint8_t gpioId,
	AtomGpioPinAssignment* result);

} // namespace amdgpu_rdna4

#endif
