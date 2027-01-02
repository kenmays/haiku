#include "atom_bios_command_table.h"

namespace amdgpu_rdna4 {

namespace {

static uint16_t
ReadLe16(const uint8_t* data)
{
	return uint16_t(data[0]) | (uint16_t(data[1]) << 8);
}

static bool
RangeIsValid(size_t imageSize, size_t offset, size_t length)
{
	return offset <= imageSize && length <= imageSize - offset;
}

} // anonymous namespace


AtomBiosCommandTableStatus
FindDcn401TransmitterControlV17Table(const uint8_t* bios, size_t biosSize,
	AtomBiosCommandTableView* view)
{
	if (bios == nullptr || view == nullptr)
		return AtomBiosCommandTableStatus::InvalidArgument;

	// PCI option-ROM signature and the legacy ATi/ATOM signatures used by
	// the ATOM ROM header. Every subsequent read is range-checked.
	if (!RangeIsValid(biosSize, 0, 2))
		return AtomBiosCommandTableStatus::InvalidRomSignature;
	if (ReadLe16(bios) != 0xaa55)
		return AtomBiosCommandTableStatus::InvalidRomSignature;
	static const uint8_t kAtiSignature[] = {
		' ', '7', '6', '1', '2', '9', '5', '5', '2', '0'
	};
	if (!RangeIsValid(biosSize, 0x30, sizeof(kAtiSignature))
		|| __builtin_memcmp(bios + 0x30, kAtiSignature,
			sizeof(kAtiSignature)) != 0) {
		return AtomBiosCommandTableStatus::InvalidAtiSignature;
	}
	if (!RangeIsValid(biosSize, 0x48, 2))
		return AtomBiosCommandTableStatus::InvalidRomHeader;
	const uint16_t romHeaderOffset = ReadLe16(bios + 0x48);
	if (!RangeIsValid(biosSize, romHeaderOffset, 0x20))
		return AtomBiosCommandTableStatus::InvalidRomHeader;
	if (__builtin_memcmp(bios + romHeaderOffset + 4, "ATOM", 4) != 0)
		return AtomBiosCommandTableStatus::InvalidAtomSignature;
	const uint16_t romHeaderSize = ReadLe16(bios + romHeaderOffset);
	if (romHeaderSize < 0x20
		|| !RangeIsValid(biosSize, romHeaderOffset, romHeaderSize)) {
		return AtomBiosCommandTableStatus::InvalidRomHeader;
	}

	const uint16_t masterOffset =
		ReadLe16(bios + romHeaderOffset + 0x1e);
	if (masterOffset == 0)
		return AtomBiosCommandTableStatus::MasterCommandTableMissing;
	if (!RangeIsValid(biosSize, masterOffset, 4))
		return AtomBiosCommandTableStatus::MasterCommandTableOutOfBounds;
	const uint16_t masterSize = ReadLe16(bios + masterOffset);
	const size_t requiredMasterBytes = 4
		+ size_t(kAtomMasterCommandTableEntryCount) * sizeof(uint16_t);
	if (masterSize < requiredMasterBytes
		|| !RangeIsValid(biosSize, masterOffset, masterSize)) {
		return AtomBiosCommandTableStatus::MasterCommandTableOutOfBounds;
	}

	const uint16_t commandOffset = ReadLe16(bios + masterOffset + 4
		+ size_t(kAtomDig1TransmitterControlEntry) * sizeof(uint16_t));
	if (commandOffset == 0)
		return AtomBiosCommandTableStatus::TransmitterControlMissing;
	if (!RangeIsValid(biosSize, commandOffset, 6))
		return AtomBiosCommandTableStatus::TransmitterControlOutOfBounds;

	const uint16_t commandSize = ReadLe16(bios + commandOffset);
	if (commandSize < 6
		|| !RangeIsValid(biosSize, commandOffset, commandSize)) {
		return AtomBiosCommandTableStatus::TransmitterControlOutOfBounds;
	}
	const uint8_t formatRevision = bios[commandOffset + 2] & 0x3f;
	const uint8_t contentRevision = bios[commandOffset + 3] & 0x3f;
	if (formatRevision != 1 || contentRevision != 7)
		return AtomBiosCommandTableStatus::UnsupportedTransmitterControlRevision;

	const uint16_t attributes = ReadLe16(bios + commandOffset + 4);
	const uint16_t workspaceBytes = (attributes & 0x00ff) * 4;
	const uint16_t parameterBytes = ((attributes >> 8) & 0x007f) * 4;
	if (parameterBytes < kAtomTransmitterControlV17ParameterBytes)
		return AtomBiosCommandTableStatus::InsufficientParameterSpace;

	AtomBiosCommandTableView decoded = {};
	decoded.romHeaderOffset = romHeaderOffset;
	decoded.masterCommandTableOffset = masterOffset;
	decoded.commandTableOffset = commandOffset;
	decoded.commandTableSize = commandSize;
	decoded.parameterSpaceBytes = parameterBytes;
	decoded.workspaceBytes = workspaceBytes;
	decoded.formatRevision = formatRevision;
	decoded.contentRevision = contentRevision;
	*view = decoded;
	return AtomBiosCommandTableStatus::Ok;
}

} // namespace amdgpu_rdna4
