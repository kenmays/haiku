/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#include "psp_device_memory.h"

#include <limits>

namespace amd::rdna4 {
namespace {

bool
IsPowerOfTwo(uint64_t value)
{
	return value != 0 && (value & (value - 1)) == 0;
}


bool
IsValidDomain(PspV14MemoryDomain domain)
{
	return domain == PspV14MemoryDomain::Vram
		|| domain == PspV14MemoryDomain::Gtt;
}


bool
IsRangeValid(uint64_t totalSize, uint64_t offset, uint64_t size)
{
	return size != 0 && offset <= totalSize && size <= totalSize - offset;
}

} // namespace


PspV14DeviceMemoryStatus
AcquirePspV14DeviceMemory(const PspV14MemoryProvider& provider,
	uint64_t size, uint64_t alignment, uint32_t allowedDomains,
	PspV14DeviceMemory* memory)
{
	if (memory == nullptr || memory->acquired || size == 0
		|| !IsPowerOfTwo(alignment) || allowedDomains == 0
		|| (allowedDomains & ~kPspV14MemoryDomainMask) != 0
		|| provider.context == nullptr || provider.allocate == nullptr
		|| provider.release == nullptr || provider.syncForDevice == nullptr
		|| provider.syncForCpu == nullptr) {
		return PspV14DeviceMemoryStatus::InvalidArgument;
	}

	PspV14MemoryAllocation allocation{};
	if (!provider.allocate(provider.context, size, alignment, allowedDomains,
			&allocation)) {
		return PspV14DeviceMemoryStatus::AllocationFailed;
	}

	const uint32_t actualDomain = allocation.domain
		== PspV14MemoryDomain::Vram ? kPspV14MemoryDomainVram
		: allocation.domain == PspV14MemoryDomain::Gtt
			? kPspV14MemoryDomainGtt : 0;
	const bool addressOverflows = size > std::numeric_limits<uint64_t>::max()
		- allocation.mcAddress;
	if (allocation.cpuAddress == nullptr || allocation.handle == nullptr
		|| !IsValidDomain(allocation.domain)
		|| (allowedDomains & actualDomain) == 0
		|| allocation.size < size || allocation.mcAddress == 0
		|| (allocation.mcAddress & (alignment - 1)) != 0
		|| addressOverflows) {
		if (!provider.release(provider.context, &allocation)) {
			memory->allocation = allocation;
			memory->providerContext = provider.context;
			memory->release = provider.release;
			memory->syncForDevice = provider.syncForDevice;
			memory->syncForCpu = provider.syncForCpu;
			memory->acquired = true;
			return PspV14DeviceMemoryStatus::ReleaseFailed;
		}
		return PspV14DeviceMemoryStatus::InvalidAllocation;
	}

	if (!provider.syncForDevice(provider.context, &allocation, 0, size)) {
		if (!provider.release(provider.context, &allocation)) {
			memory->allocation = allocation;
			memory->providerContext = provider.context;
			memory->release = provider.release;
			memory->syncForDevice = provider.syncForDevice;
			memory->syncForCpu = provider.syncForCpu;
			memory->acquired = true;
			return PspV14DeviceMemoryStatus::ReleaseFailed;
		}
		return PspV14DeviceMemoryStatus::SyncFailed;
	}

	memory->allocation = allocation;
	memory->providerContext = provider.context;
	memory->release = provider.release;
	memory->syncForDevice = provider.syncForDevice;
	memory->syncForCpu = provider.syncForCpu;
	memory->acquired = true;
	return PspV14DeviceMemoryStatus::Ok;
}


PspV14DeviceMemoryStatus
ReleasePspV14DeviceMemory(PspV14DeviceMemory* memory)
{
	if (memory == nullptr)
		return PspV14DeviceMemoryStatus::InvalidArgument;
	if (!memory->acquired)
		return PspV14DeviceMemoryStatus::NotAcquired;
	if (memory->release == nullptr)
		return PspV14DeviceMemoryStatus::InvalidArgument;
	if (!memory->release(memory->providerContext, &memory->allocation))
		return PspV14DeviceMemoryStatus::ReleaseFailed;
	*memory = {};
	return PspV14DeviceMemoryStatus::Ok;
}


PspV14DeviceMemoryStatus
SyncPspV14DeviceMemoryForDevice(PspV14DeviceMemory* memory,
	uint64_t offset, uint64_t size)
{
	if (memory == nullptr || !memory->acquired)
		return PspV14DeviceMemoryStatus::NotAcquired;
	if (memory->syncForDevice == nullptr)
		return PspV14DeviceMemoryStatus::InvalidArgument;
	if (!IsRangeValid(memory->allocation.size, offset, size))
		return PspV14DeviceMemoryStatus::OutOfRange;
	return memory->syncForDevice(memory->providerContext,
			&memory->allocation, offset, size)
		? PspV14DeviceMemoryStatus::Ok
		: PspV14DeviceMemoryStatus::SyncFailed;
}


PspV14DeviceMemoryStatus
SyncPspV14DeviceMemoryForCpu(PspV14DeviceMemory* memory,
	uint64_t offset, uint64_t size)
{
	if (memory == nullptr || !memory->acquired)
		return PspV14DeviceMemoryStatus::NotAcquired;
	if (memory->syncForCpu == nullptr)
		return PspV14DeviceMemoryStatus::InvalidArgument;
	if (!IsRangeValid(memory->allocation.size, offset, size))
		return PspV14DeviceMemoryStatus::OutOfRange;
	return memory->syncForCpu(memory->providerContext,
			&memory->allocation, offset, size)
		? PspV14DeviceMemoryStatus::Ok
		: PspV14DeviceMemoryStatus::SyncFailed;
}


PspV14DeviceMemoryStatus
GetPspV14DeviceMemoryAddress(const PspV14DeviceMemory* memory,
	uint64_t offset, uint64_t size, uint64_t* mcAddress)
{
	if (memory == nullptr || !memory->acquired)
		return PspV14DeviceMemoryStatus::NotAcquired;
	if (mcAddress == nullptr || !IsRangeValid(memory->allocation.size,
			offset, size)
		|| offset > std::numeric_limits<uint64_t>::max()
			- memory->allocation.mcAddress) {
		return PspV14DeviceMemoryStatus::OutOfRange;
	}
	*mcAddress = memory->allocation.mcAddress + offset;
	return PspV14DeviceMemoryStatus::Ok;
}

} // namespace amd::rdna4
