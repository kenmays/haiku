/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_firmware.h"

namespace amd::rdna4 {
namespace {

uint16_t
ReadLe16(const uint8_t* bytes)
{
	return static_cast<uint16_t>(bytes[0])
		| static_cast<uint16_t>(bytes[1]) << 8;
}

uint32_t
ReadLe32(const uint8_t* bytes)
{
	return static_cast<uint32_t>(bytes[0])
		| static_cast<uint32_t>(bytes[1]) << 8
		| static_cast<uint32_t>(bytes[2]) << 16
		| static_cast<uint32_t>(bytes[3]) << 24;
}

bool
RangeFits(size_t offset, size_t length, size_t limit)
{
	return offset <= limit && length <= limit - offset;
}

} // namespace


PspV14FirmwareSelectionStatus
SelectPspV14FirmwareNames(uint8_t ipMajor, uint8_t ipMinor,
	uint8_t ipRevision, bool kickerFirmware, PspV14FirmwareNames* names)
{
	if (names == nullptr)
		return PspV14FirmwareSelectionStatus::InvalidArgument;
	PspV14FirmwareNames selected{};
	if (ipMajor != 14 || ipMinor != 0)
		return PspV14FirmwareSelectionStatus::UnsupportedIpVersion;

	if (ipRevision == 2) {
		selected.sos = kickerFirmware
			? "amdgpu/psp_14_0_2_sos_kicker.bin"
			: "amdgpu/psp_14_0_2_sos.bin";
		selected.ta = kickerFirmware
			? "amdgpu/psp_14_0_2_ta_kicker.bin"
			: "amdgpu/psp_14_0_2_ta.bin";
	} else if (ipRevision == 3) {
		selected.sos = kickerFirmware
			? "amdgpu/psp_14_0_3_sos_kicker.bin"
			: "amdgpu/psp_14_0_3_sos.bin";
		selected.ta = kickerFirmware
			? "amdgpu/psp_14_0_3_ta_kicker.bin"
			: "amdgpu/psp_14_0_3_ta.bin";
	} else {
		return PspV14FirmwareSelectionStatus::UnsupportedIpVersion;
	}

	*names = selected;
	return PspV14FirmwareSelectionStatus::Ok;
}


PspFirmwareStatus
AcquirePspV14FirmwareBundle(const PspV14FirmwareProvider& provider,
	uint8_t ipMajor, uint8_t ipMinor, uint8_t ipRevision,
	bool kickerFirmware, PspV14FirmwareBundle* bundle)
{
	if (bundle == nullptr || bundle->acquired
		|| provider.load == nullptr || provider.release == nullptr) {
		return PspFirmwareStatus::InvalidProvider;
	}

	PspV14FirmwareNames names{};
	const PspV14FirmwareSelectionStatus selection
		= SelectPspV14FirmwareNames(ipMajor, ipMinor, ipRevision,
			kickerFirmware, &names);
	if (selection != PspV14FirmwareSelectionStatus::Ok) {
		return selection == PspV14FirmwareSelectionStatus::UnsupportedIpVersion
			? PspFirmwareStatus::UnexpectedIpVersion
			: PspFirmwareStatus::UnsupportedFirmwareVariant;
	}

	PspV14FirmwareBundle acquired{};
	acquired.providerContext = provider.context;
	acquired.release = provider.release;

	if (!provider.load(provider.context, names.sos, &acquired.sosData,
			&acquired.sosSize, &acquired.sosToken)
		|| acquired.sosData == nullptr || acquired.sosSize == 0
		|| acquired.sosToken == nullptr) {
		if (acquired.sosToken != nullptr)
			provider.release(provider.context, acquired.sosToken);
		return PspFirmwareStatus::FirmwareUnavailable;
	}

	PspFirmwareStatus status
		= ValidatePspV14Sos(acquired.sosData, acquired.sosSize, nullptr);
	if (status != PspFirmwareStatus::Ok) {
		provider.release(provider.context, acquired.sosToken);
		return status;
	}

	if (!provider.load(provider.context, names.ta, &acquired.taData,
			&acquired.taSize, &acquired.taToken)
		|| acquired.taData == nullptr || acquired.taSize < 12
		|| acquired.taToken == nullptr) {
		if (acquired.taToken != nullptr)
			provider.release(provider.context, acquired.taToken);
		provider.release(provider.context, acquired.sosToken);
		return PspFirmwareStatus::FirmwareUnavailable;
	}

	const uint16_t taHeaderMajor = ReadLe16(acquired.taData + 8);
	if (taHeaderMajor == 1) {
		status = ValidatePspV14Ta(acquired.taData, acquired.taSize, nullptr);
	} else if (taHeaderMajor == 2) {
		status = ValidatePspV14TaV2(acquired.taData, acquired.taSize, nullptr);
	} else {
		status = PspFirmwareStatus::UnsupportedHeaderVersion;
	}
	if (status != PspFirmwareStatus::Ok) {
		provider.release(provider.context, acquired.taToken);
		provider.release(provider.context, acquired.sosToken);
		return status;
	}

	acquired.acquired = true;
	*bundle = acquired;
	return PspFirmwareStatus::Ok;
}


void
ReleasePspV14FirmwareBundle(PspV14FirmwareBundle* bundle)
{
	if (bundle == nullptr || !bundle->acquired || bundle->release == nullptr)
		return;
	bundle->release(bundle->providerContext, bundle->taToken);
	bundle->release(bundle->providerContext, bundle->sosToken);
	*bundle = {};
}


PspFirmwareStatus
ValidatePspFirmwareContainer(const void* data, size_t dataSize,
	uint16_t expectedIpMajor, uint16_t expectedIpMinor,
	size_t descriptorTableOffset, uint32_t descriptorCount,
	PspFirmwareInfo* info)
{
	if (data == nullptr)
		return PspFirmwareStatus::NullData;
	if (dataSize < 44)
		return PspFirmwareStatus::Truncated;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint32_t fileSize = ReadLe32(bytes);
	const uint32_t headerSize = ReadLe32(bytes + 4);
	const uint16_t headerMajor = ReadLe16(bytes + 8);
	const uint16_t headerMinor = ReadLe16(bytes + 10);
	const uint16_t ipMajor = ReadLe16(bytes + 12);
	const uint16_t ipMinor = ReadLe16(bytes + 14);
	const uint32_t firmwareVersion = ReadLe32(bytes + 16);
	const uint32_t payloadSize = ReadLe32(bytes + 20);
	const uint32_t payloadOffset = ReadLe32(bytes + 24);

	// Linux AMDGPU's common-header validator requires the declared file size
	// to equal the actual firmware blob size. Do not accept trailing bytes.
	if (fileSize != dataSize)
		return PspFirmwareStatus::FileSizeMismatch;
	if (headerSize < 32 || headerSize > fileSize)
		return PspFirmwareStatus::InvalidHeaderSize;
	if (headerMajor != 1 || headerMinor != 0)
		return PspFirmwareStatus::UnsupportedHeaderVersion;
	if (ipMajor != expectedIpMajor || ipMinor != expectedIpMinor)
		return PspFirmwareStatus::UnexpectedIpVersion;
	if (payloadSize == 0 || payloadOffset < headerSize
		|| !RangeFits(payloadOffset, payloadSize, fileSize)) {
		return PspFirmwareStatus::InvalidPayloadRange;
	}

	if (descriptorCount == 0 || descriptorCount > headerSize / 12
		|| descriptorTableOffset < 32) {
		return PspFirmwareStatus::InvalidDescriptorTable;
	}
	const size_t descriptorBytes = static_cast<size_t>(descriptorCount) * 12;
	if (!RangeFits(descriptorTableOffset, descriptorBytes, headerSize)) {
		return PspFirmwareStatus::InvalidDescriptorTable;
	}

	for (uint32_t i = 0; i < descriptorCount; ++i) {
		const uint8_t* descriptor = bytes + descriptorTableOffset + i * 12;
		const uint32_t offset = ReadLe32(descriptor + 4);
		const uint32_t size = ReadLe32(descriptor + 8);
		// Legacy TA packages may omit an optional component. A zero-sized
		// entry must be entirely empty; present entries must fit the payload.
		if ((size == 0 && offset != 0)
			|| (size != 0 && !RangeFits(offset, size, payloadSize))) {
			return PspFirmwareStatus::InvalidDescriptorRange;
		}
	}

	if (info != nullptr) {
		info->fileSize = fileSize;
		info->firmwareVersion = firmwareVersion;
		info->headerMajor = headerMajor;
		info->headerMinor = headerMinor;
		info->ipMajor = ipMajor;
		info->ipMinor = ipMinor;
		info->payloadOffset = payloadOffset;
		info->payloadSize = payloadSize;
		info->descriptorCount = descriptorCount;
	}
	return PspFirmwareStatus::Ok;
}


namespace {

PspFirmwareStatus
ValidatePspV14LegacyContainer(const void* data, size_t dataSize,
	uint32_t expectedHeaderSize, uint32_t descriptorCount,
	PspFirmwareInfo* info)
{
	if (data == nullptr)
		return PspFirmwareStatus::NullData;
	if (dataSize < 8)
		return PspFirmwareStatus::Truncated;
	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	if (ReadLe32(bytes + 4) != expectedHeaderSize)
		return PspFirmwareStatus::InvalidHeaderSize;
	return ValidatePspFirmwareContainer(data, dataSize, 14, 0, 32,
		descriptorCount, info);
}

} // namespace


PspFirmwareStatus
ValidatePspV14Sos(const void* data, size_t dataSize, PspFirmwareInfo* info)
{
	if (data == nullptr)
		return PspFirmwareStatus::NullData;
	if (dataSize < 32)
		return PspFirmwareStatus::Truncated;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint32_t fileSize = ReadLe32(bytes);
	const uint32_t headerSize = ReadLe32(bytes + 4);
	const uint16_t major = ReadLe16(bytes + 8);
	const uint16_t minor = ReadLe16(bytes + 10);
	const uint16_t ipMajor = ReadLe16(bytes + 12);
	const uint16_t ipMinor = ReadLe16(bytes + 14);
	const uint32_t firmwareVersion = ReadLe32(bytes + 16);
	const uint32_t payloadSize = ReadLe32(bytes + 20);
	const uint32_t payloadOffset = ReadLe32(bytes + 24);

	if (fileSize != dataSize)
		return PspFirmwareStatus::FileSizeMismatch;
	if (major == 1) {
		size_t minimumHeaderSize = 0;
		switch (minor) {
			case 0: minimumHeaderSize = 44; break;
			case 1:
			case 2: minimumHeaderSize = 68; break;
			case 3: minimumHeaderSize = 116; break;
			default: return PspFirmwareStatus::UnsupportedHeaderVersion;
		}
		// Legacy PSP SOS headers have fixed C layouts for each minor
		// version. Do not accept a different PSP package (for example a TA
		// v1.0 header) merely because it is larger than the SOS structure.
		if (headerSize != minimumHeaderSize || headerSize > fileSize)
			return PspFirmwareStatus::InvalidHeaderSize;
	} else if (major == 2) {
		if (minor > 1)
			return PspFirmwareStatus::UnsupportedHeaderVersion;
		const size_t fixedSize = minor == 1 ? 40 : 36;
		if (headerSize < fixedSize || headerSize > fileSize)
			return PspFirmwareStatus::InvalidHeaderSize;
		const uint32_t count = ReadLe32(bytes + 32);
		if (count >= 26 || !RangeFits(fixedSize,
			static_cast<size_t>(count) * 16, headerSize)) {
			return PspFirmwareStatus::InvalidDescriptorTable;
		}
	} else {
		return PspFirmwareStatus::UnsupportedHeaderVersion;
	}

	if (ipMajor != 14 || ipMinor != 0)
		return PspFirmwareStatus::UnexpectedIpVersion;
	if (payloadSize == 0 || payloadOffset < headerSize
		|| !RangeFits(payloadOffset, payloadSize, fileSize)) {
		return PspFirmwareStatus::InvalidPayloadRange;
	}

	if (major == 1) {
		const uint32_t sosOffset = ReadLe32(bytes + 36);
		const uint32_t sosSize = ReadLe32(bytes + 40);
		if (sosSize == 0
			|| !RangeFits(sosOffset, sosSize, payloadSize)) {
			return PspFirmwareStatus::InvalidDescriptorRange;
		}
		if (minor == 1 || minor == 2) {
			for (uint32_t i = 0; i < 2; ++i) {
				const size_t entry = 44 + static_cast<size_t>(i) * 12;
				const uint32_t offset = ReadLe32(bytes + entry + 4);
				const uint32_t size = ReadLe32(bytes + entry + 8);
				if ((size == 0 && offset != 0)
					|| (size != 0 && !RangeFits(offset, size, sosOffset))) {
					return PspFirmwareStatus::InvalidDescriptorRange;
				}
			}
		}
		if (minor == 3) {
			// v1.3 TOC/KDB/SPL/RL and alternate SYS/SOS offsets are
			// relative to the ucode-array start.
			for (uint32_t i = 0; i < 6; ++i) {
				const size_t entry = 44 + static_cast<size_t>(i) * 12;
				const uint32_t offset = ReadLe32(bytes + entry + 4);
				const uint32_t size = ReadLe32(bytes + entry + 8);
				if ((size == 0 && offset != 0)
					|| (size != 0 && !RangeFits(offset, size, payloadSize))) {
					return PspFirmwareStatus::InvalidDescriptorRange;
				}
			}
		}
	} else {
		const uint32_t count = ReadLe32(bytes + 32);
		const size_t tableOffset = major == 2 && minor == 1 ? 40 : 36;
		bool seenPrimary[13] = {};
		bool seenAuxiliary[13] = {};
		const uint32_t auxiliaryIndex = minor == 1
			? ReadLe32(bytes + 36) : 0;
		if (minor == 1 && auxiliaryIndex > count)
			return PspFirmwareStatus::InvalidDescriptorIndex;
		const uint32_t primaryCount = count - auxiliaryIndex;
		for (uint32_t i = 0; i < count; ++i) {
			const uint8_t* entry = bytes + tableOffset
				+ static_cast<size_t>(i) * 16;
			const uint32_t type = ReadLe32(entry);
			const uint32_t offset = ReadLe32(entry + 8);
			const uint32_t size = ReadLe32(entry + 12);
			if ((size == 0 && offset != 0)
				|| (size != 0 && !RangeFits(offset, size, payloadSize))) {
				return PspFirmwareStatus::InvalidDescriptorRange;
			}
			if (type < 13) {
				// v2.1 packages can legitimately repeat component types
				// across the standard and auxiliary descriptor windows.
				if (i < primaryCount) {
					if (seenPrimary[type])
						return PspFirmwareStatus::InvalidDescriptorTable;
					seenPrimary[type] = true;
				}
				if (minor == 1 && i >= auxiliaryIndex) {
					if (seenAuxiliary[type])
						return PspFirmwareStatus::InvalidDescriptorTable;
					seenAuxiliary[type] = true;
				}
			}
		}
	}

	if (info != nullptr) {
		info->fileSize = fileSize;
		info->firmwareVersion = firmwareVersion;
		info->headerMajor = major;
		info->headerMinor = minor;
		info->ipMajor = ipMajor;
		info->ipMinor = ipMinor;
		info->payloadOffset = payloadOffset;
		info->payloadSize = payloadSize;
		info->descriptorCount = major == 2 ? ReadLe32(bytes + 32) : 1;
	}
	return PspFirmwareStatus::Ok;
}


PspFirmwareStatus
ValidatePspV14Ta(const void* data, size_t dataSize, PspFirmwareInfo* info)
{
	return ValidatePspV14LegacyContainer(data, dataSize, 92, 5, info);
}


PspFirmwareStatus
ValidatePspV14TaV2(const void* data, size_t dataSize, PspFirmwareInfo* info)
{
	if (data == nullptr)
		return PspFirmwareStatus::NullData;
	if (dataSize < 36)
		return PspFirmwareStatus::Truncated;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint32_t fileSize = ReadLe32(bytes);
	const uint32_t headerSize = ReadLe32(bytes + 4);
	const uint16_t headerMajor = ReadLe16(bytes + 8);
	const uint16_t headerMinor = ReadLe16(bytes + 10);
	const uint16_t ipMajor = ReadLe16(bytes + 12);
	const uint16_t ipMinor = ReadLe16(bytes + 14);
	const uint32_t firmwareVersion = ReadLe32(bytes + 16);
	const uint32_t payloadSize = ReadLe32(bytes + 20);
	const uint32_t payloadOffset = ReadLe32(bytes + 24);
	const uint32_t descriptorCount = ReadLe32(bytes + 32);

	if (fileSize != dataSize)
		return PspFirmwareStatus::FileSizeMismatch;
	if (headerSize < 36 || headerSize > fileSize)
		return PspFirmwareStatus::InvalidHeaderSize;
	if (headerMajor != 2 || headerMinor != 0)
		return PspFirmwareStatus::UnsupportedHeaderVersion;
	if (ipMajor != 14 || ipMinor != 0)
		return PspFirmwareStatus::UnexpectedIpVersion;
	if (payloadSize == 0 || payloadOffset < headerSize
		|| !RangeFits(payloadOffset, payloadSize, fileSize)) {
		return PspFirmwareStatus::InvalidPayloadRange;
	}
	if (descriptorCount > kPspV14TaV2MaxDescriptors
		|| !RangeFits(36, static_cast<size_t>(descriptorCount) * 16,
			headerSize)) {
		return PspFirmwareStatus::InvalidDescriptorTable;
	}

	bool seen[9] = {};
	for (uint32_t i = 0; i < descriptorCount; ++i) {
		const uint8_t* entry = bytes + 36 + static_cast<size_t>(i) * 16;
		const uint32_t type = ReadLe32(entry);
		const uint32_t offset = ReadLe32(entry + 8);
		const uint32_t size = ReadLe32(entry + 12);
		if ((size == 0 && offset != 0)
			|| (size != 0 && !RangeFits(offset, size, payloadSize))) {
			return PspFirmwareStatus::InvalidDescriptorRange;
		}
		if (type < 9) {
			if (seen[type])
				return PspFirmwareStatus::InvalidDescriptorTable;
			seen[type] = true;
		}
	}

	if (info != nullptr) {
		info->fileSize = fileSize;
		info->firmwareVersion = firmwareVersion;
		info->headerMajor = headerMajor;
		info->headerMinor = headerMinor;
		info->ipMajor = ipMajor;
		info->ipMinor = ipMinor;
		info->payloadOffset = payloadOffset;
		info->payloadSize = payloadSize;
		info->descriptorCount = descriptorCount;
	}
	return PspFirmwareStatus::Ok;
}


PspFirmwareStatus
ResolvePspV14TaV2Components(const void* data, size_t dataSize,
	PspV14TaV2Component* components, size_t componentCapacity,
	size_t* componentCount)
{
	if (data == nullptr || componentCount == nullptr)
		return PspFirmwareStatus::NullData;
	PspFirmwareInfo info{};
	PspFirmwareStatus status = ValidatePspV14TaV2(data, dataSize, &info);
	if (status != PspFirmwareStatus::Ok)
		return status;
	if (components == nullptr && info.descriptorCount != 0)
		return PspFirmwareStatus::NullData;
	if (componentCapacity < info.descriptorCount)
		return PspFirmwareStatus::InvalidDescriptorTable;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint8_t* payload = bytes + info.payloadOffset;
	PspV14TaV2Component resolved[kPspV14TaV2MaxDescriptors] = {};
	for (uint32_t i = 0; i < info.descriptorCount; ++i) {
		const uint8_t* entry = bytes + 36 + static_cast<size_t>(i) * 16;
		const uint32_t type = ReadLe32(entry);
		const uint32_t version = ReadLe32(entry + 4);
		const uint32_t offset = ReadLe32(entry + 8);
		const uint32_t size = ReadLe32(entry + 12);
		resolved[i].type = static_cast<PspV14TaV2FirmwareType>(type);
		resolved[i].firmware.firmwareVersion = version;
		resolved[i].firmware.size = size;
		if (size != 0)
			resolved[i].firmware.data = payload + offset;
	}
	for (uint32_t i = 0; i < info.descriptorCount; ++i)
		components[i] = resolved[i];
	*componentCount = info.descriptorCount;
	return PspFirmwareStatus::Ok;
}


PspFirmwareStatus
ResolvePspV14SosFirmware(const void* data, size_t dataSize,
	PspV14SosComponent* components, size_t componentCapacity,
	size_t* componentCount, uint32_t* auxiliaryFirmwareIndex)
{
	if (data == nullptr || componentCount == nullptr
		|| auxiliaryFirmwareIndex == nullptr) {
		return PspFirmwareStatus::NullData;
	}
	PspFirmwareInfo info{};
	PspFirmwareStatus status = ValidatePspV14Sos(data, dataSize, &info);
	if (status != PspFirmwareStatus::Ok)
		return status;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint8_t* payload = bytes + info.payloadOffset;
	PspV14SosComponent resolved[kPspV14SosMaxDescriptors] = {};
	size_t count = 0;
	uint32_t auxiliaryIndex = 0;
	auto append = [&](PspV14SosFirmwareType type, uint32_t version,
		uint32_t offset, uint32_t size, uint32_t descriptorIndex) -> bool {
		if (size == 0)
			return offset == 0;
		if (count >= kPspV14SosMaxDescriptors
			|| !RangeFits(offset, size, info.payloadSize))
			return false;
		resolved[count].type = type;
		resolved[count].firmware.data = payload + offset;
		resolved[count].firmware.size = size;
		resolved[count].firmware.firmwareVersion = version;
		resolved[count].descriptorIndex = descriptorIndex;
		++count;
		return true;
	};

	if (info.headerMajor == 1) {
		const uint32_t sosVersion = ReadLe32(bytes + 32);
		const uint32_t sosOffset = ReadLe32(bytes + 36);
		const uint32_t sosSize = ReadLe32(bytes + 40);
		if (!append(PspV14SosFirmwareType::SystemDriver, 0, 0,
			sosOffset, 0)
			|| !append(PspV14SosFirmwareType::SecureOs, sosVersion,
				sosOffset, sosSize, 1)) {
			return PspFirmwareStatus::InvalidComponentLayout;
		}

		if (info.headerMinor == 1 || info.headerMinor == 2) {
			for (uint32_t i = 0; i < 2; ++i) {
				const size_t entry = 44 + static_cast<size_t>(i) * 12;
				const uint32_t version = ReadLe32(bytes + entry);
				const uint32_t offset = ReadLe32(bytes + entry + 4);
				const uint32_t size = ReadLe32(bytes + entry + 8);
				const PspV14SosFirmwareType type = i == 0
					? (info.headerMinor == 1
						? PspV14SosFirmwareType::TableOfContents
						: PspV14SosFirmwareType::Unknown)
					: PspV14SosFirmwareType::KeyDatabase;
				if (type != PspV14SosFirmwareType::Unknown
					&& !append(type, version, offset, size, 2 + i)) {
					return PspFirmwareStatus::InvalidComponentLayout;
				}
			}
		}
		if (info.headerMinor == 3) {
			const PspV14SosFirmwareType types[] = {
				PspV14SosFirmwareType::TableOfContents,
				PspV14SosFirmwareType::KeyDatabase,
				PspV14SosFirmwareType::SplTable,
				PspV14SosFirmwareType::RlDriver
			};
			for (uint32_t i = 0; i < 4; ++i) {
				const size_t entry = 44 + static_cast<size_t>(i) * 12;
				if (!append(types[i], ReadLe32(bytes + entry),
					ReadLe32(bytes + entry + 4),
					ReadLe32(bytes + entry + 8), 2 + i)) {
					return PspFirmwareStatus::InvalidComponentLayout;
				}
			}
			for (uint32_t i = 0; i < 2; ++i) {
				const size_t entry = 92 + static_cast<size_t>(i) * 12;
				const PspV14SosFirmwareType type = i == 0
					? PspV14SosFirmwareType::AuxSystemDriver
					: PspV14SosFirmwareType::AuxSecureOs;
				if (!append(type, ReadLe32(bytes + entry),
					ReadLe32(bytes + entry + 4),
					ReadLe32(bytes + entry + 8), 6 + i)) {
					return PspFirmwareStatus::InvalidComponentLayout;
				}
			}
		}
	} else {
		const uint32_t descriptorCount = ReadLe32(bytes + 32);
		const size_t tableOffset = info.headerMinor == 1 ? 40 : 36;
		auxiliaryIndex = info.headerMinor == 1 ? ReadLe32(bytes + 36) : 0;
		for (uint32_t i = 0; i < descriptorCount; ++i) {
			const uint8_t* entry = bytes + tableOffset
				+ static_cast<size_t>(i) * 16;
			const uint32_t type = ReadLe32(entry);
			const uint32_t version = ReadLe32(entry + 4);
			const uint32_t offset = ReadLe32(entry + 8);
			const uint32_t size = ReadLe32(entry + 12);
			if (type == 0 || type > 12 || size == 0)
				continue;
			if (!append(static_cast<PspV14SosFirmwareType>(type),
				version, offset, size, i)) {
				return PspFirmwareStatus::InvalidComponentLayout;
			}
		}
	}

	if (components == nullptr && count != 0)
		return PspFirmwareStatus::NullData;
	if (componentCapacity < count)
		return PspFirmwareStatus::InvalidDescriptorTable;
	for (size_t i = 0; i < count; ++i)
		components[i] = resolved[i];
	*componentCount = count;
	*auxiliaryFirmwareIndex = auxiliaryIndex;
	return PspFirmwareStatus::Ok;
}


PspFirmwareStatus
ResolvePspV14SosComponents(const void* data, size_t dataSize,
	PspFirmwareComponent* sysDriver, PspFirmwareComponent* secureOs)
{
	if (data == nullptr || sysDriver == nullptr || secureOs == nullptr)
		return PspFirmwareStatus::NullData;

	PspV14SosComponent components[kPspV14SosMaxDescriptors] = {};
	size_t count = 0;
	uint32_t auxiliaryIndex = 0;
	PspFirmwareStatus status = ResolvePspV14SosFirmware(data, dataSize,
		components, kPspV14SosMaxDescriptors, &count, &auxiliaryIndex);
	if (status != PspFirmwareStatus::Ok)
		return status;
	const PspV14SosComponent* sys = nullptr;
	const PspV14SosComponent* sos = nullptr;
	for (size_t i = 0; i < count; ++i) {
		if (components[i].type == PspV14SosFirmwareType::SystemDriver)
			sys = &components[i];
		if (components[i].type == PspV14SosFirmwareType::SecureOs)
			sos = &components[i];
	}
	if (sys == nullptr || sos == nullptr)
		return PspFirmwareStatus::InvalidComponentLayout;
	*sysDriver = sys->firmware;
	*secureOs = sos->firmware;
	return PspFirmwareStatus::Ok;

}


PspFirmwareStatus
ResolvePspV14TaComponents(const void* data, size_t dataSize,
	PspFirmwareComponent* components, size_t componentCapacity)
{
	if (data == nullptr || components == nullptr)
		return PspFirmwareStatus::NullData;
	if (componentCapacity < kPspV14TaComponentCount)
		return PspFirmwareStatus::InvalidDescriptorTable;

	PspFirmwareInfo info{};
	PspFirmwareStatus status = ValidatePspV14Ta(data, dataSize, &info);
	if (status != PspFirmwareStatus::Ok)
		return status;

	const uint8_t* payload = static_cast<const uint8_t*>(data)
		+ info.payloadOffset;
	PspFirmwareComponent resolved[kPspV14TaComponentCount] = {};
	for (uint32_t i = 0; i < kPspV14TaComponentCount; ++i) {
		PspFirmwareDescriptor descriptor{};
		status = ReadPspFirmwareDescriptor(data, dataSize, 32,
			kPspV14TaComponentCount, i, &descriptor);
		if (status != PspFirmwareStatus::Ok)
			return status;

		resolved[i].firmwareVersion = descriptor.firmwareVersion;
		resolved[i].size = descriptor.size;
		if (descriptor.size != 0) {
			// In PSP TA v1.0 Linux uses the XGMI payload base for XGMI/RAS
			// and the HDCP payload base for HDCP/DTM/Secure Display. Both
			// bases are the common ucode-array start in this package format.
			if (!RangeFits(descriptor.offset, descriptor.size,
					info.payloadSize)) {
				return PspFirmwareStatus::InvalidComponentLayout;
			}
			resolved[i].data = payload + descriptor.offset;
		}
	}
	for (uint32_t i = 0; i < kPspV14TaComponentCount; ++i)
		components[i] = resolved[i];
	return PspFirmwareStatus::Ok;
}


PspFirmwareStatus
ReadPspFirmwareDescriptor(const void* data, size_t dataSize,
	size_t descriptorTableOffset, uint32_t descriptorCount,
	uint32_t descriptorIndex, PspFirmwareDescriptor* descriptor)
{
	if (descriptor == nullptr)
		return PspFirmwareStatus::NullData;
	if (descriptorIndex >= descriptorCount)
		return PspFirmwareStatus::InvalidDescriptorIndex;

	PspFirmwareInfo info{};
	PspFirmwareStatus status = ValidatePspFirmwareContainer(data, dataSize,
		14, 0, descriptorTableOffset, descriptorCount, &info);
	if (status != PspFirmwareStatus::Ok)
		return status;

	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	const uint8_t* entry = bytes + descriptorTableOffset
		+ static_cast<size_t>(descriptorIndex) * 12;
	descriptor->firmwareVersion = ReadLe32(entry);
	descriptor->offset = ReadLe32(entry + 4);
	descriptor->size = ReadLe32(entry + 8);
	return PspFirmwareStatus::Ok;
}


const char*
PspFirmwareStatusName(PspFirmwareStatus status)
{
	switch (status) {
		case PspFirmwareStatus::Ok: return "ok";
		case PspFirmwareStatus::NullData: return "null data";
		case PspFirmwareStatus::Truncated: return "truncated";
		case PspFirmwareStatus::FileSizeMismatch: return "file size mismatch";
		case PspFirmwareStatus::InvalidHeaderSize: return "invalid header size";
		case PspFirmwareStatus::UnsupportedHeaderVersion: return "unsupported header version";
		case PspFirmwareStatus::UnexpectedIpVersion: return "unexpected IP version";
		case PspFirmwareStatus::InvalidPayloadRange: return "invalid payload range";
		case PspFirmwareStatus::InvalidDescriptorTable: return "invalid descriptor table";
		case PspFirmwareStatus::InvalidDescriptorRange: return "invalid descriptor range";
		case PspFirmwareStatus::InvalidDescriptorIndex: return "invalid descriptor index";
		case PspFirmwareStatus::InvalidComponentLayout: return "invalid component layout";
		case PspFirmwareStatus::InvalidProvider: return "invalid firmware provider";
		case PspFirmwareStatus::FirmwareUnavailable: return "firmware unavailable";
		case PspFirmwareStatus::UnsupportedFirmwareVariant: return "unsupported firmware variant";
	}
	return "unknown";
}

} // namespace amd::rdna4
