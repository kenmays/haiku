#include "haiku_discovery_bootstrap.h"

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kMmRccConfigMemsize = 0x0de3;
static const uint32_t kMmMp0SmnC2Pmsg33 = 0x16061;
static const uint32_t kMmDriverScratch0 = 0x0094;
static const uint32_t kMmDriverScratch1 = 0x0095;
static const uint32_t kMmDriverScratch2 = 0x0096;

static const uint32_t kIfwiReadyBit = 0x80000000;
static const uint32_t kIfwiPollLimit = 2000;
static const uint32_t kIfwiPollDelayMicroseconds = 1000;

} // anonymous namespace


HaikuDiscoveryBootstrapReader::HaikuDiscoveryBootstrapReader(
	volatile uint8_t* mmioBase, size_t mmioSize)
	:
	fMmioBase(mmioBase),
	fMmioSize(mmioSize)
{
}


status_t
HaikuDiscoveryBootstrapReader::ReadRegisterIndex(uint32_t registerIndex,
	uint32_t* value) const
{
	if (fMmioBase == nullptr || value == nullptr)
		return B_BAD_VALUE;

	const uint64_t byteOffset = (uint64_t)registerIndex * sizeof(uint32_t);
	if (byteOffset > fMmioSize
		|| sizeof(uint32_t) > fMmioSize - byteOffset) {
		return B_BAD_VALUE;
	}

	__sync_synchronize();
	*value = *(volatile uint32_t*)(fMmioBase + byteOffset);
	__sync_synchronize();
	return B_OK;
}


status_t
HaikuDiscoveryBootstrapReader::Read(
	DiscoveryBootstrapRegisters* registers) const
{
	if (registers == nullptr || fMmioBase == nullptr)
		return B_BAD_VALUE;

	uint32_t message = 0;
	bool ready = false;
	for (uint32_t i = 0; i < kIfwiPollLimit; ++i) {
		status_t status = ReadRegisterIndex(kMmMp0SmnC2Pmsg33, &message);
		if (status != B_OK)
			return status;
		if ((message & kIfwiReadyBit) != 0) {
			ready = true;
			break;
		}
		snooze(kIfwiPollDelayMicroseconds);
	}
	if (!ready)
		return B_TIMED_OUT;

	DiscoveryBootstrapRegisters result = {};
	result.ifwiReady = true;
	status_t status = ReadRegisterIndex(kMmRccConfigMemsize,
		&result.rccConfigMemsizeMb);
	if (status != B_OK)
		return status;
	status = ReadRegisterIndex(kMmDriverScratch0, &result.driverScratch0);
	if (status != B_OK)
		return status;
	status = ReadRegisterIndex(kMmDriverScratch1, &result.driverScratch1);
	if (status != B_OK)
		return status;
	status = ReadRegisterIndex(kMmDriverScratch2, &result.driverScratch2);
	if (status != B_OK)
		return status;

	*registers = result;
	return B_OK;
}

} // namespace amdgpu_rdna4
