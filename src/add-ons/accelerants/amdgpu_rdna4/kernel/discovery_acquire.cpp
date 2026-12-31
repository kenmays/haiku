#include "discovery_acquire.h"

#include <string.h>

namespace amdgpu_rdna4 {

namespace {

static bool
ReleaseOnFailure(DiscoveryTmrReader& reader, AcquiredIpDiscovery* acquired)
{
	if (!acquired->tmrReserved)
		return true;
	if (!reader.ReleaseTmr(acquired->location))
		return false;
	acquired->tmrReserved = false;
	return true;
}

} // anonymous namespace


bool
IsDefaultVramTmrSignatureValid(DiscoveryTmrReader& reader,
	uint64_t vramSizeBytes)
{
	if (vramSizeBytes < kDiscoveryTmrOffset)
		return false;

	uint8_t signatureBytes[sizeof(uint32_t)] = {};
	if (!reader.ReadVram(vramSizeBytes - kDiscoveryTmrOffset,
		signatureBytes, sizeof(signatureBytes))) {
		return false;
	}
	const uint32_t signature = (uint32_t)signatureBytes[0]
		| ((uint32_t)signatureBytes[1] << 8)
		| ((uint32_t)signatureBytes[2] << 16)
		| ((uint32_t)signatureBytes[3] << 24);
	return signature == kIpDiscoveryBinarySignature;
}


DiscoveryAcquireStatus
AcquireIpDiscovery(const DiscoveryTmrInputs& inputs,
	DiscoveryTmrReader& reader, uint8_t* buffer, size_t bufferCapacity,
	IpDiscoveryInfo* info, AcquiredIpDiscovery* acquired)
{
	if (buffer == nullptr || info == nullptr || acquired == nullptr
		|| acquired->tmrReserved) {
		return DiscoveryAcquireStatus::InvalidArgument;
	}

	DiscoveryTmrLocation location = {};
	if (ResolveDiscoveryTmr(inputs, &location) != DiscoveryTmrStatus::Ok)
		return DiscoveryAcquireStatus::ResolveFailed;
	if (bufferCapacity < location.size)
		return DiscoveryAcquireStatus::BufferTooSmall;

	if (location.reserveTmr) {
		if (!reader.ReserveTmr(location))
			return DiscoveryAcquireStatus::ReserveFailed;
		acquired->location = location;
		acquired->tmrReserved = true;
	}

	if (location.inSystemMemory) {
		const uint8_t* mappedAddress = nullptr;
		void* cookie = nullptr;
		if (!reader.MapSystemMemory(location.offset, location.size,
				&mappedAddress, &cookie) || mappedAddress == nullptr) {
			if (mappedAddress != nullptr || cookie != nullptr)
				reader.UnmapSystemMemory(cookie, mappedAddress, location.size);
			if (!ReleaseOnFailure(reader, acquired))
				return DiscoveryAcquireStatus::TmrReleaseFailed;
			return DiscoveryAcquireStatus::MapFailed;
		}
		memcpy(buffer, mappedAddress, location.size);
		reader.UnmapSystemMemory(cookie, mappedAddress, location.size);
	} else if (!reader.ReadVram(location.offset, buffer, location.size)) {
		if (!ReleaseOnFailure(reader, acquired))
			return DiscoveryAcquireStatus::TmrReleaseFailed;
		return DiscoveryAcquireStatus::ReadFailed;
	}

	if (ParseIpDiscoveryV4(buffer, location.size, info) != IpDiscoveryStatus::Ok) {
		if (!ReleaseOnFailure(reader, acquired))
			return DiscoveryAcquireStatus::TmrReleaseFailed;
		return DiscoveryAcquireStatus::ParseFailed;
	}

	acquired->location = location;
	return DiscoveryAcquireStatus::Ok;
}


bool
ReleaseAcquiredIpDiscovery(DiscoveryTmrReader& reader,
	AcquiredIpDiscovery* acquired)
{
	if (acquired == nullptr)
		return false;
	if (!acquired->tmrReserved)
		return true;
	if (!reader.ReleaseTmr(acquired->location))
		return false;
	acquired->tmrReserved = false;
	return true;
}

} // namespace amdgpu_rdna4
