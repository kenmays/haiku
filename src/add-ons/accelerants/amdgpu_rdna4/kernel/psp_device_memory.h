/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_DEVICE_MEMORY_H
#define AMDGPU_RDNA4_PSP_DEVICE_MEMORY_H

#include <cstdint>

namespace amd::rdna4 {

enum class PspV14MemoryDomain : uint8_t {
	Invalid = 0,
	Vram,
	Gtt
};

constexpr uint32_t kPspV14MemoryDomainVram = 1u << 0;
constexpr uint32_t kPspV14MemoryDomainGtt = 1u << 1;
constexpr uint32_t kPspV14MemoryDomainMask
	= kPspV14MemoryDomainVram | kPspV14MemoryDomainGtt;

// The PSP GPCOM interface consumes a memory-controller-visible address.
// This is deliberately not named GPU virtual address: the provider must
// return the address produced by its VRAM/GTT buffer-object mapping.
struct PspV14MemoryAllocation {
	void* cpuAddress;
	uint64_t mcAddress;
	uint64_t size;
	void* handle;
	PspV14MemoryDomain domain;
};

struct PspV14MemoryProvider {
	void* context;
	bool (*allocate)(void* context, uint64_t size, uint64_t alignment,
		uint32_t allowedDomains, PspV14MemoryAllocation* allocation);
	bool (*release)(void* context, PspV14MemoryAllocation* allocation);
	bool (*syncForDevice)(void* context,
		const PspV14MemoryAllocation* allocation, uint64_t offset,
		uint64_t size);
	bool (*syncForCpu)(void* context,
		const PspV14MemoryAllocation* allocation, uint64_t offset,
		uint64_t size);
};

struct PspV14DeviceMemory {
	PspV14MemoryAllocation allocation;
	void* providerContext;
	bool (*release)(void* context, PspV14MemoryAllocation* allocation);
	bool (*syncForDevice)(void* context,
		const PspV14MemoryAllocation* allocation, uint64_t offset,
		uint64_t size);
	bool (*syncForCpu)(void* context,
		const PspV14MemoryAllocation* allocation, uint64_t offset,
		uint64_t size);
	bool acquired;
};

enum class PspV14DeviceMemoryStatus : uint8_t {
	Ok,
	InvalidArgument,
	AllocationFailed,
	InvalidAllocation,
	SyncFailed,
	NotAcquired,
	OutOfRange,
	ReleaseFailed
};

// Acquires CPU-mappable, PSP-visible memory from a VRAM/GTT-capable provider.
// The output object must be zero-initialized and the provider context must
// remain alive until ReleasePspV14DeviceMemory() completes.
// The provider owns the platform-specific BO/GART setup and returns the
// memory-controller address, not a CPU physical address or arbitrary GPUVA.
PspV14DeviceMemoryStatus AcquirePspV14DeviceMemory(
	const PspV14MemoryProvider& provider, uint64_t size, uint64_t alignment,
	uint32_t allowedDomains, PspV14DeviceMemory* memory);
// A failed release preserves the acquired object so the caller can retry.
PspV14DeviceMemoryStatus ReleasePspV14DeviceMemory(PspV14DeviceMemory* memory);

PspV14DeviceMemoryStatus SyncPspV14DeviceMemoryForDevice(
	PspV14DeviceMemory* memory, uint64_t offset, uint64_t size);
PspV14DeviceMemoryStatus SyncPspV14DeviceMemoryForCpu(
	PspV14DeviceMemory* memory, uint64_t offset, uint64_t size);

// Resolves a checked subrange to an MC address for PSP ring frames and
// command descriptors. The returned address is never a CPU pointer.
PspV14DeviceMemoryStatus GetPspV14DeviceMemoryAddress(
	const PspV14DeviceMemory* memory, uint64_t offset, uint64_t size,
	uint64_t* mcAddress);

} // namespace amd::rdna4

#endif
