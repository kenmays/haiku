#include "../kernel/psp_device_memory.h"

#include <cassert>
#include <cstdint>
#include <limits>

using namespace amd::rdna4;

struct FakeProvider {
	PspV14MemoryAllocation allocation{};
	uint32_t allocateCalls = 0;
	uint32_t releaseCalls = 0;
	uint32_t syncDeviceCalls = 0;
	uint32_t syncCpuCalls = 0;
	bool allocateResult = true;
	bool syncDeviceResult = true;
	bool syncCpuResult = true;
	uint64_t lastSyncOffset = 0;
	uint64_t lastSyncSize = 0;
};

static bool
Allocate(void* context, uint64_t size, uint64_t alignment,
	uint32_t allowedDomains, PspV14MemoryAllocation* allocation)
{
	FakeProvider* fake = static_cast<FakeProvider*>(context);
	++fake->allocateCalls;
	(void)alignment;
	(void)allowedDomains;
	if (!fake->allocateResult)
		return false;
	*allocation = fake->allocation;
	if (allocation->size == 0)
		allocation->size = size;
	return true;
}

static bool
Release(void* context, PspV14MemoryAllocation* allocation)
{
	FakeProvider* fake = static_cast<FakeProvider*>(context);
	++fake->releaseCalls;
	*allocation = {};
	return true;
}

static bool
SyncDevice(void* context, const PspV14MemoryAllocation*,
	uint64_t offset, uint64_t size)
{
	FakeProvider* fake = static_cast<FakeProvider*>(context);
	++fake->syncDeviceCalls;
	fake->lastSyncOffset = offset;
	fake->lastSyncSize = size;
	return fake->syncDeviceResult;
}

static bool
SyncCpu(void* context, const PspV14MemoryAllocation*,
	uint64_t offset, uint64_t size)
{
	FakeProvider* fake = static_cast<FakeProvider*>(context);
	++fake->syncCpuCalls;
	fake->lastSyncOffset = offset;
	fake->lastSyncSize = size;
	return fake->syncCpuResult;
}

static PspV14MemoryProvider
MakeProvider(FakeProvider* fake)
{
	return {fake, Allocate, Release, SyncDevice, SyncCpu};
}

int main()
{
	int cpuMemory = 0;
	int handle = 0;
	FakeProvider fake;
	fake.allocation = {&cpuMemory, 0x400000, 0x2000, &handle,
		PspV14MemoryDomain::Gtt};
	PspV14MemoryProvider provider = MakeProvider(&fake);
	PspV14DeviceMemory memory{};

	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainVram | kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::Ok);
	assert(memory.acquired);
	assert(memory.allocation.domain == PspV14MemoryDomain::Gtt);
	assert(fake.allocateCalls == 1 && fake.syncDeviceCalls == 1);
	assert(fake.lastSyncOffset == 0 && fake.lastSyncSize == 0x1000);

	uint64_t address = 0;
	assert(GetPspV14DeviceMemoryAddress(&memory, 0x100, 0x200, &address)
		== PspV14DeviceMemoryStatus::Ok);
	assert(address == 0x400100);
	assert(GetPspV14DeviceMemoryAddress(&memory, 0x1f00, 0x200, &address)
		== PspV14DeviceMemoryStatus::OutOfRange);
	assert(SyncPspV14DeviceMemoryForCpu(&memory, 0x100, 0x200)
		== PspV14DeviceMemoryStatus::Ok);
	assert(fake.syncCpuCalls == 1);
	assert(SyncPspV14DeviceMemoryForDevice(&memory, 0x1f00, 0x200)
		== PspV14DeviceMemoryStatus::OutOfRange);
	assert(ReleasePspV14DeviceMemory(&memory)
		== PspV14DeviceMemoryStatus::Ok);
	assert(!memory.acquired && fake.releaseCalls == 1);

	// Reject a provider result outside the caller's allowed domains.
	fake.allocation.domain = PspV14MemoryDomain::Vram;
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::InvalidAllocation);
	assert(fake.releaseCalls == 2);

	// Reject misaligned MC addresses and address overflow.
	fake.allocation.domain = PspV14MemoryDomain::Gtt;
	fake.allocation.mcAddress = 0x400100;
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::InvalidAllocation);
	fake.allocation.mcAddress = std::numeric_limits<uint64_t>::max()
		- 0x7ff;
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::InvalidAllocation);

	// A sync failure rolls the newly allocated object back immediately.
	fake.allocation.mcAddress = 0x400000;
	fake.syncDeviceResult = false;
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::SyncFailed);
	assert(fake.releaseCalls == 5);
	fake.syncDeviceResult = true;

	fake.allocateResult = false;
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::AllocationFailed);

	assert(AcquirePspV14DeviceMemory(provider, 0, 0x1000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::InvalidArgument);
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x3000,
		kPspV14MemoryDomainGtt, &memory)
		== PspV14DeviceMemoryStatus::InvalidArgument);
	assert(AcquirePspV14DeviceMemory(provider, 0x1000, 0x1000,
		0x80000000, &memory)
		== PspV14DeviceMemoryStatus::InvalidArgument);

	assert(SyncPspV14DeviceMemoryForCpu(&memory, 0, 4)
		== PspV14DeviceMemoryStatus::NotAcquired);
	assert(ReleasePspV14DeviceMemory(nullptr)
		== PspV14DeviceMemoryStatus::InvalidArgument);
	return 0;
}
