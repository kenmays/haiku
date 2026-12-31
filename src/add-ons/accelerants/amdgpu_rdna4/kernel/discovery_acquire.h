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
	virtual bool ReserveTmr(const DiscoveryTmrLocation& location) = 0;
	// False means ownership is still retained and the caller must retry.
	virtual bool ReleaseTmr(const DiscoveryTmrLocation& location) = 0;
	virtual bool ReadVram(uint64_t offset, uint8_t* destination,
		size_t size) = 0;
	virtual bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie) = 0;
	virtual void UnmapSystemMemory(void* cookie, const uint8_t* address,
		size_t size) = 0;
};

struct AcquiredIpDiscovery {
	DiscoveryTmrLocation location;
	bool tmrReserved;

	AcquiredIpDiscovery()
		:
		location(),
		tmrReserved(false)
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
	TmrReleaseFailed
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
