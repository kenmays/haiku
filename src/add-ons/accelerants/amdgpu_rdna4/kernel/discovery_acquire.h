/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Platform-neutral IP Discovery TMR read/copy/parse coordinator.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DISCOVERY_ACQUIRE_H
#define HAIKU_AMDGPU_RDNA4_DISCOVERY_ACQUIRE_H

#include "discovery_tmr.h"
#include "ip_discovery.h"

namespace amdgpu_rdna4 {

class DiscoveryTmrReader {
public:
	virtual ~DiscoveryTmrReader() {}
	// Must verify the complete page-rounded range against trusted firmware
	// memory descriptors. The default rejects system-memory TMR access.
	virtual bool IsSystemMemoryRangeReserved(uint64_t, size_t) const
	{
		return false;
	}
	virtual bool ReserveTmr(const DiscoveryTmrLocation& location) = 0;
	// False means ownership is still retained and the caller must retry.
	virtual bool ReleaseTmr(const DiscoveryTmrLocation& location) = 0;
	virtual bool ReadVram(uint64_t offset, uint8_t* destination,
		size_t size) = 0;
	virtual bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie) = 0;
	virtual bool UnmapSystemMemory(void* cookie, const uint8_t* address,
		size_t size) = 0;
};

struct AcquiredIpDiscovery {
	DiscoveryTmrLocation location;
	bool tmrReserved;
	bool systemMemoryMapped;
	void* systemMemoryCookie;
	const uint8_t* systemMemoryAddress;
	size_t systemMemorySize;

	AcquiredIpDiscovery()
		:
		location(),
		tmrReserved(false),
		systemMemoryMapped(false),
		systemMemoryCookie(nullptr),
		systemMemoryAddress(nullptr),
		systemMemorySize(0)
	{
	}
};

enum class DiscoveryAcquireStatus : uint8_t {
	Ok,
	InvalidArgument,
	ResolveFailed,
	BufferTooSmall,
	ReserveFailed,
	ReadFailed,
	MapFailed,
	ParseFailed,
	TmrReleaseFailed,
	SystemMemoryUnmapFailed
};

bool IsDefaultVramTmrSignatureValid(DiscoveryTmrReader& reader,
	uint64_t vramSizeBytes);

DiscoveryAcquireStatus AcquireIpDiscovery(const DiscoveryTmrInputs& inputs,
	DiscoveryTmrReader& reader, uint8_t* buffer, size_t bufferCapacity,
	IpDiscoveryInfo* info, AcquiredIpDiscovery* acquired);

bool ReleaseAcquiredIpDiscovery(DiscoveryTmrReader& reader,
	AcquiredIpDiscovery* acquired);

} // namespace amdgpu_rdna4

#endif
