#include "../kernel/discovery_tmr.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	DiscoveryTmrInputs inputs = {};
	DiscoveryTmrLocation location = {};

	inputs.vramSizeBytes = 8ULL * 1024 * 1024 * 1024;
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::VramDefault);
	assert(location.offset == inputs.vramSizeBytes - kDiscoveryTmrOffset);
	assert(location.size == kDiscoveryTmrSize);
	assert(location.reserveTmr);

	inputs.defaultVramSignatureValid = true;
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::VramDefault);
	assert(location.reserveTmr);

	inputs.defaultVramSignatureValid = false;
	inputs.scratchOffsetLow = 0x12345000;
	inputs.scratchOffsetHigh = 1;
	inputs.scratchSize = 12 * 1024;
	inputs.scratchAddressSpace = DiscoveryTmrScratchAddressSpace::Vram;
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::ScratchRegisters);
	assert(location.offset == 0x112345000ULL);
	assert(location.size == 12 * 1024);
	assert(location.reserveTmr);
	assert(!location.inSystemMemory);

	inputs = {};
	inputs.hasAcpiTmr = true;
	inputs.acpiTmrBase = 0x100000000ULL;
	inputs.acpiTmrSize = 2 * 1024 * 1024;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::UnsupportedScratchAddressSpace);
	inputs.systemMemoryTmrRangeReserved = true;
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::SystemMemoryAcpi);
	assert(location.inSystemMemory);
	assert(location.offset == inputs.acpiTmrBase + inputs.acpiTmrSize
		- kDiscoveryTmrOffset);
	assert(!location.reserveTmr);

	assert(ResolveDiscoveryTmr(inputs, nullptr)
		== DiscoveryTmrStatus::InvalidArgument);
	inputs.acpiTmrSize = kDiscoveryTmrOffset - 1;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::RegionTooSmall);
	inputs.acpiTmrSize = 0x10000;
	inputs.acpiTmrBase = UINT64_MAX - 0x7fff;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::AddressOverflow);

	inputs = {};
	inputs.vramSizeBytes = kDiscoveryTmrOffset - 1;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::InvalidVramSize);
	inputs = {};
	inputs.vramSizeBytes = 1024 * 1024;
	inputs.scratchSize = 64;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::RegionTooSmall);
	inputs.scratchSize = 1024;
	inputs.scratchAddressSpace = DiscoveryTmrScratchAddressSpace::Unknown;
	inputs.vramSizeBytes = 0;
	inputs.scratchOffsetLow = 0x40000000;
	inputs.scratchOffsetHigh = 1;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::UnsupportedScratchAddressSpace);
	inputs.scratchAddressSpace = DiscoveryTmrScratchAddressSpace::SystemMemory;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::UnsupportedScratchAddressSpace);
	inputs.systemMemoryTmrRangeReserved = true;
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::ScratchRegisters);
	assert(location.offset == 0x140000000ULL);
	assert(location.size == 1024);
	assert(location.inSystemMemory && !location.reserveTmr);

	inputs.scratchOffsetLow = 0xfffffff0;
	inputs.scratchOffsetHigh = UINT32_MAX;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::AddressOverflow);
	inputs.scratchAddressSpace = DiscoveryTmrScratchAddressSpace::Vram;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::AddressOverflow);
	inputs.vramSizeBytes = 1024 * 1024;
	inputs.scratchAddressSpace = DiscoveryTmrScratchAddressSpace::Vram;
	inputs.scratchOffsetLow = 0x200000;
	inputs.scratchOffsetHigh = 0;
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::InvalidScratchRange);

	return 0;
}
