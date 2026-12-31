#include "../kernel/psp_firmware.h"

#include <cassert>
#include <cstdint>
#include <cstring>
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

static std::vector<uint8_t> MakeSos()
{
	std::vector<uint8_t> b(64, 0);
	Put32(b, 0, static_cast<uint32_t>(b.size()));
	Put32(b, 4, 44); // common header plus one PSP legacy descriptor
	Put16(b, 8, 1);
	Put16(b, 10, 0);
	Put16(b, 12, 14);
	Put16(b, 14, 0);
	Put32(b, 16, 0x12345678);
	Put32(b, 20, 20); // ucode payload bytes
	Put32(b, 24, 44); // payload starts immediately after header
	Put32(b, 32, 0x10203040); // SOS firmware version
	Put32(b, 36, 0); // SOS descriptor offset relative to payload
	Put32(b, 40, 20);
	return b;
}

int main()
{
	auto blob = MakeSos();
	PspFirmwareInfo info{};
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		32, 1, &info) == PspFirmwareStatus::Ok);
	assert(info.fileSize == 64 && info.firmwareVersion == 0x12345678);
	assert(info.payloadOffset == 44 && info.payloadSize == 20);
	assert(info.descriptorCount == 1);

	assert(ValidatePspFirmwareContainer(nullptr, 64, 14, 0, 32, 1, nullptr)
		== PspFirmwareStatus::NullData);
	assert(ValidatePspFirmwareContainer(blob.data(), 31, 14, 0, 32, 1, nullptr)
		== PspFirmwareStatus::Truncated);

	auto bad = blob;
	Put32(bad, 0, 63);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::FileSizeMismatch);
	bad = blob;
	Put32(bad, 4, 31);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::InvalidHeaderSize);
	bad = blob;
	Put16(bad, 8, 2);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::UnsupportedHeaderVersion);
	bad = blob;
	Put16(bad, 12, 13);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::UnexpectedIpVersion);
	bad = blob;
	Put32(bad, 24, 60);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::InvalidPayloadRange);
	bad = blob;
	Put32(bad, 40, 21);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::InvalidDescriptorRange);
	bad = blob;
	Put32(bad, 36, 0xffffffffu);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::InvalidDescriptorRange);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		32, 0, nullptr) == PspFirmwareStatus::InvalidDescriptorTable);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		48, 1, nullptr) == PspFirmwareStatus::InvalidDescriptorTable);
	return 0;
}
