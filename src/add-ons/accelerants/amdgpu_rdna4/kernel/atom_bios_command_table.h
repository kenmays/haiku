/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Bounds-checked ATOMBIOS master command-table lookup for Navi48 DP output.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOM_BIOS_COMMAND_TABLE_H
#define HAIKU_AMDGPU_RDNA4_ATOM_BIOS_COMMAND_TABLE_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint16_t kAtomMasterCommandTableEntryCount = 81;
static const uint16_t kAtomDig1TransmitterControlEntry = 76;
static const uint16_t kAtomTransmitterControlV17ParameterBytes = 60;

struct AtomBiosCommandTableView {
	uint16_t romHeaderOffset;
	uint16_t masterCommandTableOffset;
	uint16_t commandTableOffset;
	uint16_t commandTableSize;
	uint16_t parameterSpaceBytes;
	uint16_t workspaceBytes;
	uint8_t formatRevision;
	uint8_t contentRevision;
};

enum class AtomBiosCommandTableStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidRomSignature,
	InvalidAtiSignature,
	InvalidAtomSignature,
	InvalidRomHeader,
	MasterCommandTableMissing,
	MasterCommandTableOutOfBounds,
	TransmitterControlMissing,
	TransmitterControlOutOfBounds,
	UnsupportedTransmitterControlRevision,
	InsufficientParameterSpace
};

// Locates DIG1TransmitterControl in the ATOM master command table and
// accepts only the v1.7 parameter layout required by the HPO request builder.
// It never executes firmware bytecode.
AtomBiosCommandTableStatus FindDcn401TransmitterControlV17Table(
	const uint8_t* bios, size_t biosSize, AtomBiosCommandTableView* view);

} // namespace amdgpu_rdna4

#endif
