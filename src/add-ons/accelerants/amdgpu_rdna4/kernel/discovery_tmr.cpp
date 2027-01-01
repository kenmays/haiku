#include "discovery_tmr.h"

#include <stddef.h>

namespace amdgpu_rdna4 {

DiscoveryTmrStatus
ResolveDiscoveryTmr(const DiscoveryTmrInputs& inputs,
	DiscoveryTmrLocation* result)
{
	if (result == nullptr)
		return DiscoveryTmrStatus::InvalidArgument;

	DiscoveryTmrLocation location = {};
	if (inputs.vramSizeBytes != 0) {
		if (inputs.vramSizeBytes < kDiscoveryTmrOffset)
			return DiscoveryTmrStatus::InvalidVramSize;

		const uint64_t defaultOffset = inputs.vramSizeBytes
			- kDiscoveryTmrOffset;
		if (inputs.defaultVramSignatureValid) {
			location.source = DiscoveryTmrSource::VramDefault;
			location.offset = defaultOffset;
			location.size = kDiscoveryTmrSize;
			location.reserveTmr = true;
			*result = location;
			return DiscoveryTmrStatus::Ok;
		}
	}

	// AMDGPU prefers the PSP-published TMR location in driver scratch
	// registers when its size register is nonzero.
	if (inputs.scratchSize != 0) {
		const uint64_t scratchOffset = ((uint64_t)inputs.scratchOffsetHigh
			<< 32) | inputs.scratchOffsetLow;
		if (inputs.scratchSize < 80)
			return DiscoveryTmrStatus::RegionTooSmall;

		// Scratch registers publish an address, not an address-space tag.
		// Never infer VRAM/system RAM from a zero VRAM-size register. Until
		// system-memory scratch has a verified reservation lease, accept it
		// only when the caller explicitly identifies the range as VRAM.
		if (inputs.scratchAddressSpace != DiscoveryTmrScratchAddressSpace::Vram)
			return DiscoveryTmrStatus::UnsupportedScratchAddressSpace;
		if (scratchOffset > UINT64_MAX - inputs.scratchSize)
			return DiscoveryTmrStatus::AddressOverflow;
		if (inputs.vramSizeBytes != 0
			&& (scratchOffset > inputs.vramSizeBytes
				|| inputs.scratchSize > inputs.vramSizeBytes - scratchOffset)) {
			return DiscoveryTmrStatus::InvalidScratchRange;
		}

		location.source = DiscoveryTmrSource::ScratchRegisters;
		location.offset = scratchOffset;
		location.size = inputs.scratchSize;
		location.reserveTmr = true;
		location.inSystemMemory = false;
		*result = location;
		return DiscoveryTmrStatus::Ok;
	}

	if (inputs.vramSizeBytes != 0) {
		location.source = DiscoveryTmrSource::VramDefault;
		location.offset = inputs.vramSizeBytes - kDiscoveryTmrOffset;
		location.size = kDiscoveryTmrSize;
		location.reserveTmr = true;
		*result = location;
		return DiscoveryTmrStatus::Ok;
	}

	// When VRAM is absent, AMDGPU falls back to the ACPI-reported system
	// memory TMR and places the discovery blob at its final 64 KiB.
	if (!inputs.hasAcpiTmr)
		return DiscoveryTmrStatus::InvalidAcpiRange;
	if (inputs.acpiTmrSize < kDiscoveryTmrOffset)
		return DiscoveryTmrStatus::RegionTooSmall;
	if (inputs.acpiTmrBase > UINT64_MAX - inputs.acpiTmrSize)
		return DiscoveryTmrStatus::AddressOverflow;

	location.source = DiscoveryTmrSource::SystemMemoryAcpi;
	location.offset = inputs.acpiTmrBase + inputs.acpiTmrSize
		- kDiscoveryTmrOffset;
	location.size = kDiscoveryTmrSize;
	location.reserveTmr = false;
	location.inSystemMemory = true;
	*result = location;
	return DiscoveryTmrStatus::Ok;
}

} // namespace amdgpu_rdna4
