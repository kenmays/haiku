#include "../kernel/atom_bios_command_table.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

static void
WriteLe16(uint8_t* data, uint16_t value)
{
	data[0] = value & 0xff;
	data[1] = value >> 8;
}

static void
BuildValidBios(uint8_t* bios, size_t size)
{
	memset(bios, 0, size);
	WriteLe16(bios, 0xaa55);
	memcpy(bios + 0x30, " 761295520", 10);
	WriteLe16(bios + 0x48, 0x80);
	WriteLe16(bios + 0x80, 0x22);
	memcpy(bios + 0x84, "ATOM", 4);
	WriteLe16(bios + 0x9e, 0x100);

	const uint16_t masterSize = 4
		+ kAtomMasterCommandTableEntryCount * 2;
	WriteLe16(bios + 0x100, masterSize);
	bios[0x102] = 1;
	bios[0x103] = 1;
	WriteLe16(bios + 0x100 + 4
		+ kAtomDig1TransmitterControlEntry * 2, 0x200);

	WriteLe16(bios + 0x200, 0x80);
	bios[0x202] = 1;
	bios[0x203] = 7;
	WriteLe16(bios + 0x204, 15 << 8); // 15 dwords = 60-byte parameter space.
}

int
main()
{
	uint8_t bios[0x400];
	BuildValidBios(bios, sizeof(bios));
	AtomBiosCommandTableView view = {};
	assert(FindDcn401TransmitterControlV17Table(bios, sizeof(bios),
		&view) == AtomBiosCommandTableStatus::Ok);
	assert(view.romHeaderOffset == 0x80);
	assert(view.masterCommandTableOffset == 0x100);
	assert(view.commandTableOffset == 0x200);
	assert(view.commandTableSize == 0x80);
	assert(view.parameterSpaceBytes == 60);
	assert(view.workspaceBytes == 0);
	assert(view.formatRevision == 1 && view.contentRevision == 7);

	assert(FindDcn401TransmitterControlV17Table(nullptr, sizeof(bios),
		&view) == AtomBiosCommandTableStatus::InvalidArgument);
	assert(FindDcn401TransmitterControlV17Table(bios, sizeof(bios),
		nullptr) == AtomBiosCommandTableStatus::InvalidArgument);

	uint8_t invalid[sizeof(bios)];
	memcpy(invalid, bios, sizeof(bios));
	invalid[0] = 0;
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::InvalidRomSignature);

	memcpy(invalid, bios, sizeof(bios));
	invalid[0x30] = 'X';
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::InvalidAtiSignature);

	memcpy(invalid, bios, sizeof(bios));
	invalid[0x84] = 'X';
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::InvalidAtomSignature);

	memcpy(invalid, bios, sizeof(bios));
	WriteLe16(invalid + 0x9e, 0);
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::MasterCommandTableMissing);

	memcpy(invalid, bios, sizeof(bios));
	WriteLe16(invalid + 0x100, 8);
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::MasterCommandTableOutOfBounds);

	memcpy(invalid, bios, sizeof(bios));
	WriteLe16(invalid + 0x100 + 4
		+ kAtomDig1TransmitterControlEntry * 2, 0);
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::TransmitterControlMissing);

	memcpy(invalid, bios, sizeof(bios));
	WriteLe16(invalid + 0x200, 0xffff);
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::TransmitterControlOutOfBounds);

	memcpy(invalid, bios, sizeof(bios));
	invalid[0x203] = 6;
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::UnsupportedTransmitterControlRevision);

	memcpy(invalid, bios, sizeof(bios));
	WriteLe16(invalid + 0x204, 14 << 8);
	assert(FindDcn401TransmitterControlV17Table(invalid, sizeof(invalid),
		&view) == AtomBiosCommandTableStatus::InsufficientParameterSpace);

	return 0;
}
