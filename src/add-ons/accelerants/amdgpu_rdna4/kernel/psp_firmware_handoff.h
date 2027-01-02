/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Flat, versioned userland-to-kernel PSP firmware handoff request.
 * The request contains inline SOS and TA blobs; it never contains user
 * pointers nested inside the payload.
 */
#ifndef HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_HANDOFF_H
#define HAIKU_AMDGPU_RDNA4_PSP_FIRMWARE_HANDOFF_H

#include <cstddef>
#include <cstdint>

namespace amd::rdna4 {

constexpr uint32_t kPspFirmwareHandoffMagic = 0x31465350; // "PSF1"
constexpr uint16_t kPspFirmwareHandoffVersion = 1;
constexpr uint32_t kPspFirmwareHandoffFlagKicker = 1u << 0;
constexpr uint32_t kPspFirmwareHandoffMaxBlobSize = 16 * 1024 * 1024;
constexpr size_t kPspFirmwareHandoffMaxRequestSize
	= sizeof(uint32_t) * 7 + sizeof(uint16_t) * 2
		+ 2 * kPspFirmwareHandoffMaxBlobSize;

struct PspFirmwareHandoffRequest {
	uint32_t magic;
	uint32_t totalSize;
	uint16_t version;
	uint16_t headerSize;
	uint32_t flags;
	uint32_t sosOffset;
	uint32_t sosSize;
	uint32_t taOffset;
	uint32_t taSize;
};

static_assert(sizeof(PspFirmwareHandoffRequest) == 32,
	"PSP firmware handoff ABI must remain 32 bytes");

enum class PspFirmwareHandoffStatus : uint8_t {
	Ok,
	NullBuffer,
	Truncated,
	BadMagic,
	UnsupportedVersion,
	InvalidHeader,
	InvalidFlags,
	InvalidRange,
	OverlappingBlobs,
	InvalidSos,
	InvalidTa
};

struct PspFirmwareHandoffView {
	const uint8_t* sosData;
	size_t sosSize;
	const uint8_t* taData;
	size_t taSize;
	bool kickerFirmware;
};

// Validates a single flat request and both PSP firmware containers. Returned
// pointers borrow the request buffer and remain valid only while it is held.
PspFirmwareHandoffStatus ValidatePspFirmwareHandoff(const void* buffer,
	size_t bufferSize, PspFirmwareHandoffView* view);

} // namespace amd::rdna4

#endif
