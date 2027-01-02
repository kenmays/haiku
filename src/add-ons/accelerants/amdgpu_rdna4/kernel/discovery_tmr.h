/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Resolves the AMD IP Discovery Trusted Memory Region location.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DISCOVERY_TMR_H
#define HAIKU_AMDGPU_RDNA4_DISCOVERY_TMR_H

#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint32_t kDiscoveryTmrSize = 10 * 1024;
static const uint32_t kDiscoveryTmrOffset = 64 * 1024;

enum class DiscoveryTmrScratchAddressSpace : uint8_t {
	Unknown,
	Vram,
	SystemMemory
};

enum class DiscoveryTmrSource : uint8_t {
	VramDefault,
	ScratchRegisters,
	SystemMemoryAcpi
};

enum class DiscoveryTmrStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidVramSize,
	InvalidScratchRange,
	InvalidAcpiRange,
	AddressOverflow,
	RegionTooSmall,
	UnsupportedScratchAddressSpace
};

struct DiscoveryTmrInputs {
	uint64_t vramSizeBytes;
	bool defaultVramSignatureValid;
	uint32_t scratchOffsetLow;
	uint32_t scratchOffsetHigh;
	uint32_t scratchSize;
	DiscoveryTmrScratchAddressSpace scratchAddressSpace;
	// Resolver gate. AcquireIpDiscovery() always overwrites this from the
	// active reader's firmware-reservation validator before resolving.
	bool systemMemoryTmrRangeReserved;
	bool hasAcpiTmr;
	uint64_t acpiTmrBase;
	uint64_t acpiTmrSize;
};

struct DiscoveryTmrLocation {
	DiscoveryTmrSource source;
	uint64_t offset;
	uint32_t size;
	bool reserveTmr;
	bool inSystemMemory;
};

DiscoveryTmrStatus ResolveDiscoveryTmr(const DiscoveryTmrInputs& inputs,
	DiscoveryTmrLocation* result);

} // namespace amdgpu_rdna4

#endif
