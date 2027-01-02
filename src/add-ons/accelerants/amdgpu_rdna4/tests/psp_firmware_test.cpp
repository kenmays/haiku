#include "../kernel/psp_firmware.h"
#include "../kernel/haiku_psp_firmware_provider.h"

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
	Put32(b, 36, 8); // SYS_DRV length; SOS follows it in the payload
	Put32(b, 40, 12);
	return b;
}

struct FakeFirmwareSource {
	std::vector<uint8_t>* sos;
	std::vector<uint8_t>* ta;
	int loads;
	int releases;
	bool failTa;
};

static bool LoadFakeFirmware(void* context, const char* path,
	const uint8_t** data, size_t* size, void** token)
{
	auto& source = *static_cast<FakeFirmwareSource*>(context);
	if (path == nullptr || data == nullptr || size == nullptr || token == nullptr)
		return false;
	const bool isSos = std::strstr(path, "_sos") != nullptr;
	if (!isSos && source.failTa) {
		*token = reinterpret_cast<void*>(static_cast<uintptr_t>(2));
		return false;
	}
	std::vector<uint8_t>& blob = isSos ? *source.sos : *source.ta;
	*data = blob.data();
	*size = blob.size();
	++source.loads;
	*token = reinterpret_cast<void*>(static_cast<uintptr_t>(source.loads));
	return true;
}

static void ReleaseFakeFirmware(void* context, void* token)
{
	auto& source = *static_cast<FakeFirmwareSource*>(context);
	assert(token != nullptr);
	++source.releases;
}

int main()
{
	assert(amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("amdgpu/psp_14_0_2_sos.bin"));
	assert(amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("amdgpu/psp_14_0_3_ta.bin"));
	assert(!amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("amdgpu/psp_14_0_2_sos_kicker.bin"));
	assert(!amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("../amdgpu/psp_14_0_2_sos.bin"));
	assert(!amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("/boot/system/data/firmware/amdgpu/psp_14_0_2_sos.bin"));
	assert(!amdgpu_rdna4::IsHaikuPspV14FirmwarePathAllowed("amdgpu/psp_14_0_4_sos.bin"));

	PspV14FirmwareNames firmwareNames{};
	assert(SelectPspV14FirmwareNames(14, 0, 2, false, &firmwareNames)
		== PspV14FirmwareSelectionStatus::Ok);
	assert(std::strcmp(firmwareNames.sos, "amdgpu/psp_14_0_2_sos.bin") == 0);
	assert(std::strcmp(firmwareNames.ta, "amdgpu/psp_14_0_2_ta.bin") == 0);
	assert(SelectPspV14FirmwareNames(14, 0, 2, true, &firmwareNames)
		== PspV14FirmwareSelectionStatus::Ok);
	assert(std::strcmp(firmwareNames.sos,
		"amdgpu/psp_14_0_2_sos_kicker.bin") == 0);
	assert(std::strcmp(firmwareNames.ta,
		"amdgpu/psp_14_0_2_ta_kicker.bin") == 0);
	assert(SelectPspV14FirmwareNames(14, 0, 3, false, &firmwareNames)
		== PspV14FirmwareSelectionStatus::Ok);
	assert(std::strcmp(firmwareNames.sos, "amdgpu/psp_14_0_3_sos.bin") == 0);
	assert(SelectPspV14FirmwareNames(14, 0, 3, true, &firmwareNames)
		== PspV14FirmwareSelectionStatus::Ok);
	assert(std::strcmp(firmwareNames.sos,
		"amdgpu/psp_14_0_3_sos_kicker.bin") == 0);
	assert(std::strcmp(firmwareNames.ta,
		"amdgpu/psp_14_0_3_ta_kicker.bin") == 0);
	assert(SelectPspV14FirmwareNames(14, 0, 4, false, &firmwareNames)
		== PspV14FirmwareSelectionStatus::UnsupportedIpVersion);
	assert(SelectPspV14FirmwareNames(13, 0, 3, false, &firmwareNames)
		== PspV14FirmwareSelectionStatus::UnsupportedIpVersion);
	assert(SelectPspV14FirmwareNames(14, 0, 3, false, nullptr)
		== PspV14FirmwareSelectionStatus::InvalidArgument);


	auto blob = MakeSos();
	PspFirmwareInfo info{};
	assert(ValidatePspV14Sos(blob.data(), blob.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		32, 1, &info) == PspFirmwareStatus::Ok);
	assert(info.fileSize == 64 && info.firmwareVersion == 0x12345678);
	assert(info.payloadOffset == 44 && info.payloadSize == 20);
	assert(info.descriptorCount == 1);

	PspFirmwareDescriptor descriptor{};
	assert(ReadPspFirmwareDescriptor(blob.data(), blob.size(), 32, 1, 0,
		&descriptor) == PspFirmwareStatus::Ok);
	assert(descriptor.size == 12 && descriptor.firmwareVersion == 0x10203040);
	assert(descriptor.offset == 8);

	PspFirmwareComponent sysDriver{}, secureOs{};
	assert(ResolvePspV14SosComponents(blob.data(), blob.size(),
		&sysDriver, &secureOs) == PspFirmwareStatus::Ok);
	assert(sysDriver.data == blob.data() + 44 && sysDriver.size == 8);
	assert(secureOs.data == blob.data() + 52 && secureOs.size == 12);
	assert(secureOs.firmwareVersion == 0x10203040);
	assert(ReadPspFirmwareDescriptor(blob.data(), blob.size(), 32, 1, 1,
		&descriptor) == PspFirmwareStatus::InvalidDescriptorIndex);

	auto ta = MakeTa();
	assert(ValidatePspV14Ta(ta.data(), ta.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(info.descriptorCount == 5 && info.payloadSize == 36);
	// Build a PSP TA v2.0 package: common header, count, two 16-byte
	// descriptors, then the ucode-array payload.
	std::vector<uint8_t> taV2(100, 0);
	Put32(taV2, 0, static_cast<uint32_t>(taV2.size()));
	Put32(taV2, 4, 68);
	Put16(taV2, 8, 2);
	Put16(taV2, 10, 0);
	Put16(taV2, 12, 14);
	Put16(taV2, 14, 0);
	Put32(taV2, 16, 0x3456789a);
	Put32(taV2, 20, 32);
	Put32(taV2, 24, 68);
	Put32(taV2, 32, 2);
	Put32(taV2, 36, static_cast<uint32_t>(PspV14TaV2FirmwareType::Xgmi));
	Put32(taV2, 40, 0x2001);
	Put32(taV2, 44, 0);
	Put32(taV2, 48, 16);
	Put32(taV2, 52, static_cast<uint32_t>(PspV14TaV2FirmwareType::Ras));
	Put32(taV2, 56, 0x2002);
	Put32(taV2, 60, 16);
	Put32(taV2, 64, 16);
	assert(ValidatePspV14TaV2(taV2.data(), taV2.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(info.headerMajor == 2 && info.descriptorCount == 2);
	PspV14TaV2Component taV2Components[kPspV14TaV2MaxDescriptors] = {};
	size_t taV2Count = 0;
	assert(ResolvePspV14TaV2Components(taV2.data(), taV2.size(),
		taV2Components, kPspV14TaV2MaxDescriptors, &taV2Count)
		== PspFirmwareStatus::Ok);
	assert(taV2Count == 2);
	assert(taV2Components[0].type == PspV14TaV2FirmwareType::Xgmi);
	assert(taV2Components[0].firmware.data == taV2.data() + 68);
	assert(taV2Components[0].firmware.size == 16);
	assert(taV2Components[0].firmware.firmwareVersion == 0x2001);
	assert(taV2Components[1].type == PspV14TaV2FirmwareType::Ras);
	assert(taV2Components[1].firmware.data == taV2.data() + 84);
	assert(taV2Components[1].firmware.size == 16);
	assert(ResolvePspV14TaV2Components(taV2.data(), taV2.size(),
		taV2Components, 1, &taV2Count)
		== PspFirmwareStatus::InvalidDescriptorTable);
	auto badTaV2 = taV2;
	Put32(badTaV2, 44, 31);
	assert(ValidatePspV14TaV2(badTaV2.data(), badTaV2.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorRange);
	badTaV2 = taV2;
	Put32(badTaV2, 52, static_cast<uint32_t>(PspV14TaV2FirmwareType::Xgmi));
	assert(ValidatePspV14TaV2(badTaV2.data(), badTaV2.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);
	badTaV2 = taV2;
	Put32(badTaV2, 32, kPspV14TaV2MaxDescriptors + 1);
	assert(ValidatePspV14TaV2(badTaV2.data(), badTaV2.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);

	assert(ValidatePspV14Sos(ta.data(), ta.size(), nullptr)
		== PspFirmwareStatus::InvalidHeaderSize);
	PspFirmwareComponent taComponents[kPspV14TaComponentCount] = {};
	assert(ResolvePspV14TaComponents(ta.data(), ta.size(), taComponents,
		kPspV14TaComponentCount) == PspFirmwareStatus::Ok);
	for (uint32_t i = 0; i < kPspV14TaComponentCount; ++i) {
		assert(taComponents[i].data == ta.data() + 92 + i * 4);
		assert(taComponents[i].size == 4);
		assert(taComponents[i].firmwareVersion == 0x1000 + i);
	}
	assert(ResolvePspV14TaComponents(ta.data(), ta.size(), taComponents, 4)
		== PspFirmwareStatus::InvalidDescriptorTable);
	// Optional component descriptors may be empty, but must have zero offset.
	auto optionalTa = ta;
	Put32(optionalTa, 36 + 3 * 12, 0);
	Put32(optionalTa, 40 + 3 * 12, 0);
	assert(ResolvePspV14TaComponents(optionalTa.data(), optionalTa.size(),
		taComponents, kPspV14TaComponentCount) == PspFirmwareStatus::Ok);
	assert(taComponents[3].data == nullptr && taComponents[3].size == 0);
	// A non-empty relative range that escapes the payload is rejected.
	auto badTa = ta;
	Put32(badTa, 36 + 3 * 12, 34);
	assert(ResolvePspV14TaComponents(badTa.data(), badTa.size(),
		taComponents, kPspV14TaComponentCount)
		== PspFirmwareStatus::InvalidDescriptorRange);

	for (uint32_t i = 0; i < 5; ++i) {
		assert(ReadPspFirmwareDescriptor(ta.data(), ta.size(), 32, 5, i,
			&descriptor) == PspFirmwareStatus::Ok);
		assert(descriptor.size == 4);
		assert(descriptor.firmwareVersion == 0x1000 + i);
		assert(descriptor.offset == i * 4);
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
	Put32(bad, 36, 0);
	assert(ResolvePspV14SosComponents(bad.data(), bad.size(),
		&sysDriver, &secureOs) == PspFirmwareStatus::InvalidComponentLayout);
	bad = blob;
	Put32(bad, 36, 0xffffffffu);
	assert(ValidatePspFirmwareContainer(bad.data(), bad.size(), 14, 0,
		32, 1, nullptr) == PspFirmwareStatus::InvalidDescriptorRange);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		32, 0, nullptr) == PspFirmwareStatus::InvalidDescriptorTable);
	assert(ValidatePspFirmwareContainer(blob.data(), blob.size(), 14, 0,
		48, 1, nullptr) == PspFirmwareStatus::InvalidDescriptorTable);
	assert(ReadPspFirmwareDescriptor(blob.data(), blob.size(), 32, 1, 0,
		nullptr) == PspFirmwareStatus::NullData);

	auto providerSos = MakeSos();
	auto providerTa = MakeTa();
	FakeFirmwareSource source{&providerSos, &providerTa, 0, 0, false};
	PspV14FirmwareProvider provider{&source, LoadFakeFirmware,
		ReleaseFakeFirmware};
	PspV14FirmwareBundle bundle{};
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 2, false, &bundle)
		== PspFirmwareStatus::Ok);
	assert(bundle.acquired && bundle.sosData == providerSos.data()
		&& bundle.taData == providerTa.data());
	const int loadsBeforeDuplicateAcquire = source.loads;
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 2, false, &bundle)
		== PspFirmwareStatus::InvalidProvider);
	assert(source.loads == loadsBeforeDuplicateAcquire);
	assert(source.loads == 2 && source.releases == 0);
	ReleasePspV14FirmwareBundle(&bundle);
	assert(!bundle.acquired && source.releases == 2);

	// A failed TA fetch releases the already-acquired SOS token and any
	// partially returned TA token, without publishing a partial bundle.
	source.loads = 0;
	source.releases = 0;
	source.failTa = true;
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 2, false, &bundle)
		== PspFirmwareStatus::FirmwareUnavailable);
	assert(!bundle.acquired && source.releases == 2);

	source.failTa = false;
	auto invalidTa = providerTa;
	Put32(invalidTa, 4, 31);
	source.ta = &invalidTa;
	source.releases = 0;
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 2, false, &bundle)
		== PspFirmwareStatus::InvalidHeaderSize);
	assert(source.releases == 2 && !bundle.acquired);
	source.ta = &providerTa;

	source.ta = &taV2;
	source.loads = 0;
	source.releases = 0;
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 3, false, &bundle)
		== PspFirmwareStatus::Ok);
	assert(bundle.taData == taV2.data() && bundle.taSize == taV2.size());
	ReleasePspV14FirmwareBundle(&bundle);
	assert(source.releases == 2);
	source.ta = &providerTa;

	const PspV14FirmwareProvider invalidProvider{&source, LoadFakeFirmware, nullptr};
	assert(AcquirePspV14FirmwareBundle(invalidProvider, 14, 0, 2,
		false, &bundle) == PspFirmwareStatus::InvalidProvider);
	assert(AcquirePspV14FirmwareBundle(provider, 14, 0, 2,
		true, &bundle) == PspFirmwareStatus::Ok);
	ReleasePspV14FirmwareBundle(&bundle);
	assert(!bundle.acquired);

	// PSP SOS v1.1 carries TOC/KDB offsets relative to SYS_DRV; v1.2
	// carries KDB; v1.3 carries TOC/KDB/SPL/RL offsets from ucode-array.
	auto makeLegacySos = [](uint16_t minor, size_t headerSize,
		uint32_t payloadSize) {
		std::vector<uint8_t> b(headerSize + payloadSize, 0);
		Put32(b, 0, static_cast<uint32_t>(b.size()));
		Put32(b, 4, static_cast<uint32_t>(headerSize));
		Put16(b, 8, 1); Put16(b, 10, minor);
		Put16(b, 12, 14); Put16(b, 14, 0);
		Put32(b, 16, 0x11110000 + minor);
		Put32(b, 20, payloadSize); Put32(b, 24, headerSize);
		Put32(b, 32, 0x22000000 + minor);
		Put32(b, 36, 32); Put32(b, 40, 16);
		return b;
	};
	auto sos11 = makeLegacySos(1, 68, 64);
	Put32(sos11, 44, 0x31); Put32(sos11, 48, 4); Put32(sos11, 52, 4);
	Put32(sos11, 56, 0x32); Put32(sos11, 60, 12); Put32(sos11, 64, 8);
	assert(ValidatePspV14Sos(sos11.data(), sos11.size(), &info)
		== PspFirmwareStatus::Ok);
	PspV14SosComponent sosComponents[kPspV14SosMaxDescriptors] = {};
	size_t sosCount = 0; uint32_t auxIndex = 99;
	assert(ResolvePspV14SosFirmware(sos11.data(), sos11.size(),
		sosComponents, kPspV14SosMaxDescriptors, &sosCount, &auxIndex)
		== PspFirmwareStatus::Ok);
	assert(sosCount == 4 && auxIndex == 0);
	assert(sosComponents[0].type == PspV14SosFirmwareType::SystemDriver);
	assert(sosComponents[0].firmware.size == 32);
	assert(sosComponents[1].type == PspV14SosFirmwareType::SecureOs);
	assert(sosComponents[1].firmware.data == sos11.data() + 100);
	assert(sosComponents[2].type == PspV14SosFirmwareType::TableOfContents);
	assert(sosComponents[2].firmware.data == sos11.data() + 72);
	assert(sosComponents[3].type == PspV14SosFirmwareType::KeyDatabase);
	assert(sosComponents[3].firmware.data == sos11.data() + 80);

	auto sos12 = makeLegacySos(2, 68, 64);
	Put32(sos12, 44, 0x41); Put32(sos12, 48, 0); Put32(sos12, 52, 0);
	Put32(sos12, 56, 0x42); Put32(sos12, 60, 8); Put32(sos12, 64, 8);
	assert(ResolvePspV14SosFirmware(sos12.data(), sos12.size(),
		sosComponents, kPspV14SosMaxDescriptors, &sosCount, &auxIndex)
		== PspFirmwareStatus::Ok);
	assert(sosCount == 3);
	assert(sosComponents[2].type == PspV14SosFirmwareType::KeyDatabase);
	assert(sosComponents[2].firmware.data == sos12.data() + 76);

	auto sos13 = makeLegacySos(3, 116, 96);
	const uint32_t v13Offsets[] = {4, 8, 40, 56};
	const uint32_t v13Sizes[] = {4, 8, 8, 8};
	for (uint32_t i = 0; i < 4; ++i) {
		Put32(sos13, 44 + i * 12, 0x50 + i);
		Put32(sos13, 48 + i * 12, v13Offsets[i]);
		Put32(sos13, 52 + i * 12, v13Sizes[i]);
	}
	assert(ResolvePspV14SosFirmware(sos13.data(), sos13.size(),
		sosComponents, kPspV14SosMaxDescriptors, &sosCount, &auxIndex)
		== PspFirmwareStatus::Ok);
	assert(sosCount == 6);
	assert(sosComponents[2].type == PspV14SosFirmwareType::TableOfContents);
	assert(sosComponents[2].firmware.data == sos13.data() + 120);
	assert(sosComponents[4].type == PspV14SosFirmwareType::SplTable);
	assert(sosComponents[5].type == PspV14SosFirmwareType::RlDriver);

	// Packed SOS v2.0 and v2.1 use 16-byte descriptors. v2.1 adds the
	// auxiliary split index immediately after the descriptor count.
	auto makePackedSos = [](uint16_t minor) {
		const uint32_t count = 4;
		const size_t tableOffset = minor == 1 ? 40 : 36;
		const size_t headerSize = tableOffset + count * 16;
		std::vector<uint8_t> b(headerSize + 64, 0);
		Put32(b, 0, static_cast<uint32_t>(b.size()));
		Put32(b, 4, static_cast<uint32_t>(headerSize));
		Put16(b, 8, 2); Put16(b, 10, minor);
		Put16(b, 12, 14); Put16(b, 14, 0);
		Put32(b, 16, 0x33440000 + minor);
		Put32(b, 20, 64); Put32(b, 24, static_cast<uint32_t>(headerSize));
		Put32(b, 32, count);
		if (minor == 1) Put32(b, 36, 2);
		const uint32_t types[] = {1, 2, 3, 4};
		for (uint32_t i = 0; i < count; ++i) {
			const size_t o = tableOffset + i * 16;
			Put32(b, o, types[i]); Put32(b, o + 4, 0x600 + i);
			Put32(b, o + 8, i * 16); Put32(b, o + 12, 16);
		}
		return b;
	};
	auto sos20 = makePackedSos(0);
	assert(ValidatePspV14Sos(sos20.data(), sos20.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(ResolvePspV14SosFirmware(sos20.data(), sos20.size(),
		sosComponents, kPspV14SosMaxDescriptors, &sosCount, &auxIndex)
		== PspFirmwareStatus::Ok);
	assert(sosCount == 4 && auxIndex == 0);
	assert(sosComponents[0].type == PspV14SosFirmwareType::SecureOs);
	assert(sosComponents[1].type == PspV14SosFirmwareType::SystemDriver);
	assert(sosComponents[2].type == PspV14SosFirmwareType::KeyDatabase);
	assert(sosComponents[2].firmware.data == sos20.data() + info.payloadOffset + 32);

	auto sos21 = makePackedSos(1);
	assert(ValidatePspV14Sos(sos21.data(), sos21.size(), &info)
		== PspFirmwareStatus::Ok);
	assert(ResolvePspV14SosFirmware(sos21.data(), sos21.size(),
		sosComponents, kPspV14SosMaxDescriptors, &sosCount, &auxIndex)
		== PspFirmwareStatus::Ok);
	assert(sosCount == 4 && auxIndex == 2);
	auto badSos21 = sos21;
	Put32(badSos21, 36, 5);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorIndex);
	badSos21 = sos21;
	Put32(badSos21, 4, 40);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);
	badSos21 = sos21;
	Put32(badSos21, 32, 26);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);
	badSos21 = sos21;
	// Duplicate a type within the primary window: this must fail.
	Put32(badSos21, 40 + 16, 1);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);
	badSos21 = sos21;
	// Duplicate a type within the auxiliary window: this must also fail.
	Put32(badSos21, 40 + 3 * 16, 3);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorTable);
	badSos21 = sos21;
	Put32(badSos21, 40 + 8, 60);
	assert(ValidatePspV14Sos(badSos21.data(), badSos21.size(), nullptr)
		== PspFirmwareStatus::InvalidDescriptorRange);
	assert(ResolvePspV14SosFirmware(sos21.data(), sos21.size(),
		sosComponents, 2, &sosCount, &auxIndex)
		== PspFirmwareStatus::InvalidDescriptorTable);

	return 0;
}
