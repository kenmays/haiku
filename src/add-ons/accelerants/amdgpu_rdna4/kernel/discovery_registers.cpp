#include "discovery_registers.h"

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kMmRccConfigMemsize = 0x0de3;
static const uint32_t kMmRccHwDebug = 0x10c01;
static const uint32_t kMmMp0SmnC2pmsg33 = 0x16061;
static const uint32_t kMmDriverScratch0 = 0x94;
static const uint32_t kMmDriverScratch1 = 0x95;
static const uint32_t kMmDriverScratch2 = 0x96;
static const uint32_t kIfwiReadyMask = 0x80000000;
static const uint64_t kBytesPerMegabyte = 1024ULL * 1024ULL;

} // anonymous namespace


Dcn401DiscoveryRegisterReader::Dcn401DiscoveryRegisterReader(
	Dcn401AuxMmioWindow& window)
	:
	fWindow(window)
{
}



bool
Dcn401DiscoveryRegisterReader::ReadRegister(uint32_t registerIndex,
	uint32_t* value)
{
	if (!fWindow.Lock())
		return false;
	const bool result = fWindow.Read32(0, registerIndex, value);
	fWindow.Unlock();
	return result;
}


Dcn401DiscoveryRegisterStatus
Dcn401DiscoveryRegisterReader::ReadTmrSnapshot(bool isVirtualFunction,
	uint32_t ifwiPollLimit, uint32_t pollDelayUs,
	Dcn401DiscoveryTmrSnapshot* snapshot)
{
	if (snapshot == nullptr || ifwiPollLimit == 0 || pollDelayUs == 0)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;

	Dcn401DiscoveryTmrSnapshot result = {};
	result.ifwiReady = isVirtualFunction;

	if (!isVirtualFunction) {
		for (uint32_t i = 0; i < ifwiPollLimit; ++i) {
			uint32_t message;
			if (!ReadRegister(kMmMp0SmnC2pmsg33, &message))
				return Dcn401DiscoveryRegisterStatus::MmioError;
			if ((message & kIfwiReadyMask) != 0) {
				result.ifwiReady = true;
				break;
			}
			fWindow.DelayMicroseconds(pollDelayUs);
		}
	}

	uint32_t vramSizeMb;
	if (!ReadRegister(kMmRccConfigMemsize, &vramSizeMb))
		return Dcn401DiscoveryRegisterStatus::MmioError;

	if (vramSizeMb == UINT32_MAX)
		return Dcn401DiscoveryRegisterStatus::InvalidVramSize;

	// Linux falls back to RCC_HW_DEBUG when RCC_CONFIG_MEMSIZE is zero on a
	// virtual function. Keep the register value in MiB until after validation.
	if (vramSizeMb == 0 && isVirtualFunction) {
		if (!ReadRegister(kMmRccHwDebug, &vramSizeMb))
			return Dcn401DiscoveryRegisterStatus::MmioError;
		if (vramSizeMb == UINT32_MAX)
			return Dcn401DiscoveryRegisterStatus::InvalidVramSize;
	}

	result.vramSizeBytes = (uint64_t)vramSizeMb * kBytesPerMegabyte;

	if (!ReadRegister(kMmDriverScratch2, &result.scratchSize))
		return Dcn401DiscoveryRegisterStatus::MmioError;
	if (result.scratchSize != 0) {
		if (!ReadRegister(kMmDriverScratch0,
				&result.scratchOffsetLow)
			|| !ReadRegister(kMmDriverScratch1,
				&result.scratchOffsetHigh)) {
			return Dcn401DiscoveryRegisterStatus::MmioError;
		}
	}

	*snapshot = result;
	return Dcn401DiscoveryRegisterStatus::Ok;
}



Dcn401DiscoveryRegisterStatus
Dcn401DiscoveryRegisterReader::ReadMmhubVramBase(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t mmhubInstance, uint64_t* vramMcBase)
{
	if (vramMcBase == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;

	DiscoveredIp mmhub = {};
	if (!FindDiscoveredIp(info, kMmhubHardwareId, dieId, mmhubInstance,
			&mmhub)) {
		return Dcn401DiscoveryRegisterStatus::MmhubIpNotFound;
	}
	// Navi48's Linux GMC v12.0 path selects MMHUB 4.2.0. Do not apply
	// this register layout to a different MMHUB generation.
	if (mmhub.major != 4 || mmhub.minor != 2 || mmhub.revision != 0)
		return Dcn401DiscoveryRegisterStatus::UnsupportedMmhubVersion;

	uint32_t baseOffset = 0;
	if (BuildMmhubRegisterBaseOffset(info, dieId, mmhubInstance,
			&baseOffset) != MmhubRegisterBaseStatus::Ok) {
		return Dcn401DiscoveryRegisterStatus::InvalidMmhubBase;
	}
	uint32_t baseLow = 0;
	uint32_t baseHigh = 0;
	if (!ReadRegister(baseOffset + 0x0100, &baseLow)
		|| !ReadRegister(baseOffset + 0x0101, &baseHigh)) {
		return Dcn401DiscoveryRegisterStatus::MmioError;
	}

	const uint64_t base = (static_cast<uint64_t>(baseLow) << 24)
		| (static_cast<uint64_t>(baseHigh & 0x1) << 56);
	if (base == 0 || (base & ((1ULL << 24) - 1)) != 0)
		return Dcn401DiscoveryRegisterStatus::InvalidMmhubBase;

	*vramMcBase = base;
	return Dcn401DiscoveryRegisterStatus::Ok;
}


Dcn401DiscoveryRegisterStatus
Dcn401DiscoveryRegisterReader::ApplyTmrSnapshot(
	const Dcn401DiscoveryTmrSnapshot& snapshot,
	DiscoveryTmrInputs* inputs) const
{
	if (inputs == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;

	inputs->vramSizeBytes = snapshot.vramSizeBytes;
	inputs->scratchSize = snapshot.scratchSize;
	inputs->scratchOffsetLow = snapshot.scratchOffsetLow;
	inputs->scratchOffsetHigh = snapshot.scratchOffsetHigh;

	// Match AMDGPU's address-space classification: after the VF-specific
	// RCC_HW_DEBUG fallback, a zero memory-size register means system memory;
	// a nonzero value means VRAM. This is the discriminator used by
	// amdgpu_discovery_get_tmr_info(), not a guessed address range.
	inputs->scratchAddressSpace = snapshot.vramSizeBytes == 0
		? DiscoveryTmrScratchAddressSpace::SystemMemory
		: DiscoveryTmrScratchAddressSpace::Vram;

	// This reader does not map the VRAM aperture, so the caller owns the
	// default-signature result. Preserve it: a verified default signature
	// takes precedence over scratch registers in AMDGPU.
	return Dcn401DiscoveryRegisterStatus::Ok;
}

} // namespace amdgpu_rdna4
