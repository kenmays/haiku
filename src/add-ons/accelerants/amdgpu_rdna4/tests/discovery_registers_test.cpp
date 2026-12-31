#include "../kernel/discovery_registers.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeRegisterOps : public Dcn401AuxMmioPlatformOps {
public:
	FakeRegisterOps() : delays(0), delayTotal(0), locks(0), unlocks(0) {}
	bool Lock() { ++locks; return true; }
	void Unlock() { ++unlocks; }
	void DelayMicroseconds(uint32_t delay)
	{
		++delays;
		delayTotal += delay;
	}
	uint32_t delays;
	uint32_t delayTotal;
	uint32_t locks;
	uint32_t unlocks;
};

int
main()
{
	static uint32_t registers[0x16062] = {};
	const uint32_t globalOffsets[] = {0};
	FakeRegisterOps ops;
	Dcn401AuxMmioWindow window((volatile uint8_t*)registers,
		sizeof(registers),
		globalOffsets, 1, ops);
	Dcn401DiscoveryRegisterReader reader(window);
	Dcn401DiscoveryTmrSnapshot snapshot = {};

	registers[0x16061] = 0x80000000;
	registers[0x0de3] = 16;
	registers[0x96] = 0x10000;
	registers[0x94] = 0x2000;
	registers[0x95] = 0;
	assert(reader.ReadTmrSnapshot(false, 3, 1000, &snapshot)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(snapshot.ifwiReady);
	assert(snapshot.vramSizeBytes == 16ULL * 1024 * 1024);
	assert(snapshot.scratchSize == 0x10000);
	assert(snapshot.scratchOffsetLow == 0x2000);
	assert(snapshot.scratchOffsetHigh == 0);

	DiscoveryTmrInputs inputs = {};
	inputs.hasAcpiTmr = true;
	inputs.acpiTmrBase = 0x100000;
	inputs.acpiTmrSize = 0x20000;
	assert(reader.ApplyTmrSnapshot(snapshot, &inputs)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(inputs.hasAcpiTmr && inputs.acpiTmrBase == 0x100000);
	DiscoveryTmrLocation location = {};
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::ScratchRegisters);
	assert(location.offset == 0x2000 && location.size == 0x10000);

	// If a separate VRAM reader has verified the default signature, preserve
	// that result because AMDGPU prefers the default TMR over scratch.
	inputs.defaultVramSignatureValid = true;
	assert(reader.ApplyTmrSnapshot(snapshot, &inputs)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::VramDefault);
	inputs.defaultVramSignatureValid = false;

	// No scratch descriptor uses the default VRAM TMR offset.
	registers[0x96] = 0;
	assert(reader.ReadTmrSnapshot(false, 3, 1000, &snapshot)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(reader.ApplyTmrSnapshot(snapshot, &inputs)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(ResolveDiscoveryTmr(inputs, &location) == DiscoveryTmrStatus::Ok);
	assert(location.source == DiscoveryTmrSource::VramDefault);
	assert(location.offset == 16ULL * 1024 * 1024 - kDiscoveryTmrOffset);

	// A virtual function skips IFWI polling and uses RCC_HW_DEBUG when
	// RCC_CONFIG_MEMSIZE is zero.
	registers[0x0de3] = 0;
	registers[0x10c01] = 8;
	registers[0x96] = 0;
	assert(reader.ReadTmrSnapshot(true, 3, 1000, &snapshot)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(snapshot.ifwiReady);
	assert(snapshot.vramSizeBytes == 8ULL * 1024 * 1024);
	assert(ops.delayTotal == 0);

	// Bare-metal IFWI timeout is reported as a snapshot state; Linux continues
	// to read memory sizing after its bounded wait.
	registers[0x16061] = 0;
	registers[0x0de3] = 8;
	assert(reader.ReadTmrSnapshot(false, 2, 1000, &snapshot)
		== Dcn401DiscoveryRegisterStatus::Ok);
	assert(!snapshot.ifwiReady);
	assert(ops.delayTotal >= 2000);

	registers[0x0de3] = UINT32_MAX;
	assert(reader.ReadTmrSnapshot(true, 1, 1, &snapshot)
		== Dcn401DiscoveryRegisterStatus::InvalidVramSize);

	assert(reader.ReadTmrSnapshot(false, 0, 1000, &snapshot)
		== Dcn401DiscoveryRegisterStatus::InvalidArgument);
	assert(ops.locks > 0 && ops.locks == ops.unlocks);
	return 0;
}
