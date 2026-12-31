#include "../kernel/psp_boot_firmware.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace amd::rdna4;

static void Put16(std::vector<uint8_t>& b, size_t o, uint16_t v)
{
	b[o] = static_cast<uint8_t>(v);
	b[o + 1] = static_cast<uint8_t>(v >> 8);
}
static void Put32(std::vector<uint8_t>& b, size_t o, uint32_t v)
{
	for (unsigned i = 0; i < 4; ++i)
		b[o + i] = static_cast<uint8_t>(v >> (i * 8));
}

static std::vector<uint8_t> MakeSos13()
{
	std::vector<uint8_t> b(116 + 128, 0);
	Put32(b, 0, static_cast<uint32_t>(b.size()));
	Put32(b, 4, 116); Put16(b, 8, 1); Put16(b, 10, 3);
	Put16(b, 12, 14); Put16(b, 14, 0);
	Put32(b, 16, 0x100); Put32(b, 20, 128); Put32(b, 24, 116);
	Put32(b, 32, 0x101); Put32(b, 36, 16); Put32(b, 40, 16);
	// TOC, KDB, SPL, RL: offsets from ucode array.
	const uint32_t offsets[] = {32, 48, 64, 80};
	for (uint32_t i = 0; i < 4; ++i) {
		Put32(b, 44 + i * 12, 0x200 + i);
		Put32(b, 48 + i * 12, offsets[i]);
		Put32(b, 52 + i * 12, 8);
	}
	// Alternate SYS_DRV and SOS entries from PSP SOS v1.3.
	Put32(b, 92, 0x301); Put32(b, 96, 96); Put32(b, 100, 16);
	Put32(b, 104, 0x302); Put32(b, 108, 112); Put32(b, 112, 16);
	return b;
}

static std::vector<uint8_t> MakeSos20()
{
	const uint32_t count = 3;
	const size_t headerSize = 36 + count * 16;
	std::vector<uint8_t> b(headerSize + 48, 0);
	Put32(b, 0, static_cast<uint32_t>(b.size()));
	Put32(b, 4, static_cast<uint32_t>(headerSize));
	Put16(b, 8, 2); Put16(b, 10, 0);
	Put16(b, 12, 14); Put16(b, 14, 0);
	Put32(b, 16, 0x380); Put32(b, 20, 48);
	Put32(b, 24, static_cast<uint32_t>(headerSize));
	Put32(b, 32, count);
	const uint32_t types[] = {1, 2, 12};
	for (uint32_t i = 0; i < count; ++i) {
		const size_t o = 36 + i * 16;
		Put32(b, o, types[i]); Put32(b, o + 4, 0x390 + i);
		Put32(b, o + 8, i * 16); Put32(b, o + 12, 16);
	}
	return b;
}

static std::vector<uint8_t> MakeSos21()
{
	const uint32_t count = 4;
	const size_t headerSize = 40 + count * 16;
	std::vector<uint8_t> b(headerSize + 64, 0);
	Put32(b, 0, static_cast<uint32_t>(b.size()));
	Put32(b, 4, static_cast<uint32_t>(headerSize));
	Put16(b, 8, 2); Put16(b, 10, 1);
	Put16(b, 12, 14); Put16(b, 14, 0);
	Put32(b, 16, 0x400); Put32(b, 20, 64);
	Put32(b, 24, static_cast<uint32_t>(headerSize));
	Put32(b, 32, count); Put32(b, 36, 2);
	const uint32_t types[] = {1, 2, 1, 2};
	for (uint32_t i = 0; i < count; ++i) {
		const size_t o = 40 + i * 16;
		Put32(b, o, types[i]); Put32(b, o + 4, 0x500 + i);
		Put32(b, o + 8, i * 16); Put32(b, o + 12, 16);
	}
	return b;
}

int main()
{
	PspV14BootFirmware boot{};
	PspV14FirmwareBundle bundle{};
	bundle.acquired = true;

	auto sos13 = MakeSos13();
	bundle.sosData = sos13.data(); bundle.sosSize = sos13.size();
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Primary,
		&boot) == PspFirmwareStatus::Ok);
	assert(boot.sysDriver.data == sos13.data() + 116);
	assert(boot.secureOs.data == sos13.data() + 132);
	assert(boot.keyDatabase.data == sos13.data() + 164);
	assert(boot.splTable.data == sos13.data() + 180);
	assert(boot.rasDriver.data == nullptr);
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Auxiliary,
		&boot) == PspFirmwareStatus::Ok);
	assert(boot.sysDriver.data == sos13.data() + 212);
	assert(boot.secureOs.data == sos13.data() + 228);
	assert(boot.keyDatabase.data == sos13.data() + 164);
	assert(boot.splTable.data == sos13.data() + 180);

	auto sos21 = MakeSos21();
	bundle.sosData = sos21.data(); bundle.sosSize = sos21.size();
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Primary,
		&boot) == PspFirmwareStatus::Ok);
	assert(boot.sysDriver.data == sos21.data() + 120);
	assert(boot.secureOs.data == sos21.data() + 104);
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Auxiliary,
		&boot) == PspFirmwareStatus::Ok);
	assert(boot.sysDriver.data == sos21.data() + 152);
	assert(boot.secureOs.data == sos21.data() + 136);

	// v2.0 has no alternate set and must not silently select one.
	auto sos20 = MakeSos20();
	bundle.sosData = sos20.data(); bundle.sosSize = sos20.size();
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Primary,
		&boot) == PspFirmwareStatus::Ok);
	assert(boot.sysDriver.data == sos20.data() + headerSize + 16);
	assert(boot.secureOs.data == sos20.data() + headerSize);
	// SPDM is parsed and bounds-checked but is not a PSP 14.0 boot stage.
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Auxiliary,
		&boot) == PspFirmwareStatus::UnsupportedFirmwareVariant);

	bundle.acquired = false;
	assert(BuildPspV14BootFirmware(&bundle, PspV14SosFirmwareSet::Primary,
		&boot) == PspFirmwareStatus::InvalidProvider);
	return 0;
}
