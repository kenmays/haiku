/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_boot_firmware.h"

namespace amd::rdna4 {
namespace {

bool
IsEmpty(const PspV14FirmwareComponent& component)
{
	return component.data == nullptr && component.size == 0;
}

bool
SetComponent(PspV14FirmwareComponent& destination,
	const PspFirmwareComponent& source)
{
	if (source.data == nullptr || source.size == 0 || !IsEmpty(destination))
		return false;
	destination.data = source.data;
	destination.size = source.size;
	return true;
}

bool
InV2FirmwareWindow(uint32_t index, uint32_t count, uint32_t auxiliaryIndex,
	PspV14SosFirmwareSet set)
{
	if (set == PspV14SosFirmwareSet::Primary)
		return index < count - auxiliaryIndex;
	return index >= auxiliaryIndex;
}

} // namespace


PspFirmwareStatus
BuildPspV14BootFirmware(const PspV14FirmwareBundle* bundle,
	PspV14SosFirmwareSet firmwareSet, PspV14BootFirmware* firmware)
{
	if (bundle == nullptr || firmware == nullptr || !bundle->acquired
		|| bundle->sosData == nullptr || bundle->sosSize == 0) {
		return PspFirmwareStatus::InvalidProvider;
	}

	PspFirmwareInfo info{};
	PspFirmwareStatus status = ValidatePspV14Sos(bundle->sosData,
		bundle->sosSize, &info);
	if (status != PspFirmwareStatus::Ok)
		return status;

	PspV14SosComponent components[kPspV14SosMaxDescriptors] = {};
	size_t componentCount = 0;
	uint32_t auxiliaryIndex = 0;
	status = ResolvePspV14SosFirmware(bundle->sosData, bundle->sosSize,
		components, kPspV14SosMaxDescriptors, &componentCount,
		&auxiliaryIndex);
	if (status != PspFirmwareStatus::Ok)
		return status;

	if (info.headerMajor == 2) {
		if (info.headerMinor == 0
			&& firmwareSet == PspV14SosFirmwareSet::Auxiliary) {
			return PspFirmwareStatus::UnsupportedFirmwareVariant;
		}
		if (info.headerMinor == 1
			&& (auxiliaryIndex == 0
				|| auxiliaryIndex >= info.descriptorCount)) {
			return PspFirmwareStatus::InvalidDescriptorIndex;
		}
	} else if (firmwareSet == PspV14SosFirmwareSet::Auxiliary
		&& info.headerMinor != 3) {
		return PspFirmwareStatus::UnsupportedFirmwareVariant;
	}

	PspV14BootFirmware resolved{};
	for (size_t i = 0; i < componentCount; ++i) {
		const PspV14SosComponent& component = components[i];
		bool selected = true;
		PspV14SosFirmwareType type = component.type;

		if (info.headerMajor == 2 && info.headerMinor == 1) {
			selected = InV2FirmwareWindow(component.descriptorIndex,
				info.descriptorCount, auxiliaryIndex, firmwareSet);
		} else if (info.headerMajor == 1 && info.headerMinor == 3) {
			if (firmwareSet == PspV14SosFirmwareSet::Primary) {
				selected = type != PspV14SosFirmwareType::AuxSystemDriver
					&& type != PspV14SosFirmwareType::AuxSecureOs;
			} else {
				if (type == PspV14SosFirmwareType::SystemDriver
					|| type == PspV14SosFirmwareType::SecureOs) {
					selected = false;
				} else if (type == PspV14SosFirmwareType::AuxSystemDriver) {
					type = PspV14SosFirmwareType::SystemDriver;
				} else if (type == PspV14SosFirmwareType::AuxSecureOs) {
					type = PspV14SosFirmwareType::SecureOs;
				}
			}
		}
		if (!selected)
			continue;

		bool assigned = true;
		switch (type) {
			case PspV14SosFirmwareType::SystemDriver:
				assigned = SetComponent(resolved.sysDriver, component.firmware);
				break;
			case PspV14SosFirmwareType::SecureOs:
				assigned = SetComponent(resolved.secureOs, component.firmware);
				break;
			case PspV14SosFirmwareType::KeyDatabase:
				assigned = SetComponent(resolved.keyDatabase, component.firmware);
				break;
			case PspV14SosFirmwareType::SplTable:
				assigned = SetComponent(resolved.splTable, component.firmware);
				break;
			case PspV14SosFirmwareType::SocDriver:
				assigned = SetComponent(resolved.socDriver, component.firmware);
				break;
			case PspV14SosFirmwareType::InterfaceDriver:
				assigned = SetComponent(resolved.interfaceDriver,
					component.firmware);
				break;
			case PspV14SosFirmwareType::HardwareAuthDriver:
				assigned = SetComponent(resolved.hardwareAuthDriver,
					component.firmware);
				break;
			case PspV14SosFirmwareType::RasDriver:
				assigned = SetComponent(resolved.rasDriver, component.firmware);
				break;
			case PspV14SosFirmwareType::IpKeyManagerDriver:
				assigned = SetComponent(resolved.ipKeyManagerDriver,
					component.firmware);
				break;
			case PspV14SosFirmwareType::TableOfContents:
			case PspV14SosFirmwareType::RlDriver:
				// These are parsed and range-checked but are not bootloader
				// mailbox stages in the current PSP 14.x sequence.
				break;
			case PspV14SosFirmwareType::SpdmDriver:
				// Linux's PSP 14.0 function table has no SPDM bootloader
				// callback, so this parsed descriptor is not a load stage.
				break;
			case PspV14SosFirmwareType::Unknown:
			case PspV14SosFirmwareType::AuxSystemDriver:
			case PspV14SosFirmwareType::AuxSecureOs:
				break;
		}
		if (!assigned)
			return PspFirmwareStatus::InvalidComponentLayout;
	}

	if (IsEmpty(resolved.sysDriver) || IsEmpty(resolved.secureOs))
		return PspFirmwareStatus::InvalidComponentLayout;
	*firmware = resolved;
	return PspFirmwareStatus::Ok;
}

} // namespace amd::rdna4
