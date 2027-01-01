#include "../kernel/discovery_bootstrap.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

int
main()
{
	DiscoveryBootstrapRegisters registers = {};
	registers.rccConfigMemsizeMb = 16384;
	registers.ifwiReady = true;

	DiscoveryTmrInputs inputs = {};
	assert(BuildDiscoveryTmrInputs(registers, true,
		DiscoveryTmrScratchAddressSpace::Unknown, false, 0, 0,
		&inputs) == DiscoveryBootstrapStatus::Ok);
	assert(inputs.vramSizeBytes == 16ULL * 1024 * 1024 * 1024);
	assert(inputs.defaultVramSignatureValid);
	assert(inputs.scratchSize == 0);
	DiscoveryTmrLocation location = {};
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::VramDefault);

	// Scratch offset is a 64-bit byte address assembled from registers 1:0.
	registers.rccConfigMemsizeMb = 65536;
	registers.driverScratch0 = 0x100000;
	registers.driverScratch1 = 1;
	registers.driverScratch2 = 16 * 1024;
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Vram, false, 0, 0,
		&inputs) == DiscoveryBootstrapStatus::Ok);
	assert(inputs.scratchOffsetLow == 0x100000);
	assert(inputs.scratchOffsetHigh == 1);
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::ScratchRegisters);
	assert(location.offset == 0x100100000ULL);
	assert(location.size == 16 * 1024);
	assert(!location.inSystemMemory);

	// Zero VRAM uses the ACPI TMR fallback.
	registers = {};
	registers.ifwiReady = true;
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Unknown, true,
		0x100000000ULL, 2 * 1024 * 1024, &inputs)
		== DiscoveryBootstrapStatus::Ok);
	assert(inputs.vramSizeBytes == 0);
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::UnsupportedScratchAddressSpace);
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Unknown, true,
		0x100000000ULL, 2 * 1024 * 1024, &inputs)
		== DiscoveryBootstrapStatus::Ok);
	assert(!inputs.systemMemoryTmrRangeReserved);
	assert(ResolveDiscoveryTmr(inputs, &location)
		== DiscoveryTmrStatus::UnsupportedScratchAddressSpace);
	assert(location.source == DiscoveryTmrSource::SystemMemoryAcpi);
	assert(location.inSystemMemory);

	DiscoveryTmrInputs unchanged = inputs;
	registers.ifwiReady = false;
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Unknown, true, 0, 0, &inputs)
		== DiscoveryBootstrapStatus::IfwiNotReady);
	assert(memcmp(&inputs, &unchanged, sizeof(inputs)) == 0);

	registers.ifwiReady = true;
	registers.rccConfigMemsizeMb = UINT32_MAX;
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Unknown, false, 0, 0, &inputs)
		== DiscoveryBootstrapStatus::InvalidVramSize);
	assert(memcmp(&inputs, &unchanged, sizeof(inputs)) == 0);
	assert(BuildDiscoveryTmrInputs(registers, false,
		DiscoveryTmrScratchAddressSpace::Unknown, false, 0, 0, nullptr)
		== DiscoveryBootstrapStatus::InvalidArgument);

	return 0;
}
