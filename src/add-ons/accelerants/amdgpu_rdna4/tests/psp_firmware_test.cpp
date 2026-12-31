#include "../kernel/psp_firmware.h"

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

static std::vector<uint8_t> MakeTa()
{
	std::vector<uint8_t> b(128, 0);
	Put32(b, 0, static_cast<uint32_t>(b.size()));
	Put32(b, 4, 92); // common header plus five PSP legacy descriptors
	Put16(b, 8, 1);
	Put16(b, 10, 0);
	Put16(b, 12, 14);
	Put16(b, 14, 0);
	Put32(b, 16, 0x23456789);
	Put32(b, 20, 36);
	Put32(b, 24, 92);
	for (uint32_t i = 0; i < 5; ++i) {
		Put32(b, 32 + i * 12, 0x1000 + i);
		Put32(b, 36 + i * 12, i * 4);
		Put32(b, 40 + i * 12, 4);
	}
	return b;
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
	assert(ValidatePspV14Sos(blob.data(), blob.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		32, 1, &info) == PspFirmwareStatus::Ok);
	assert(info.fileSize == 64 && info.firmwareVersion == 0x12345678);
	assert(info.payloadOffset == 44 && info.payloadSize == 20);
	assert(info.descriptorCount == 1);

	PspFirmwareComponent component{};
	assert(ExtractPspFirmwareComponent(blob.data(), blob.size(), 32, 1, 0,
		&component) == PspFirmwareStatus::Ok);
	assert(component.size == 20 && component.firmwareVersion == 0x10203040);
	assert(component.data == blob.data() + 44);
	assert(ExtractPspFirmwareComponent(blob.data(), blob.size(), 32, 1, 1,
		&component) == PspFirmwareStatus::InvalidDescriptorIndex);

	auto ta = MakeTa();
	assert(ValidatePspV14Ta(ta.data(), ta.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(ValidatePspV14Sos(ta.data(), ta.size(), nullptr)
		== PspFirmwareStatus::InvalidHeaderSize);
	assert(info.descriptorCount == 5 && info.payloadSize == 36);
	for (uint32_t i = 0; i < 5; ++i) {
		assert(ExtractPspFirmwareComponent(ta.data(), ta.size(), 32, 5, i,
			&component) == PspFirmwareStatus::Ok);
		assert(component.size == 4);
		assert(component.firmwareVersion == 0x1000 + i);
		assert(component.data == ta.data() + 92 + i * 4);
	}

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
	assert(ExtractPspFirmwareComponent(blob.data(), blob.size(), 32, 1, 0,
		nullptr) == PspFirmwareStatus::NullData);
	return 0;
}
