/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Bounds-checked AMD IP Discovery v4 parser.
 */
#ifndef HAIKU_AMDGPU_RDNA4_IP_DISCOVERY_H
#define HAIKU_AMDGPU_RDNA4_IP_DISCOVERY_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint32_t kIpDiscoveryBinarySignature = 0x28211407;
static const uint32_t kIpDiscoveryTableSignature = 0x53445049;
static const size_t kIpDiscoveryMaxDies = 16;
static const size_t kIpDiscoveryMaxBaseAddresses = 16;
static const size_t kIpDiscoveryMaxEntries = 128;

struct DiscoveredIp {
	uint16_t hardwareId;
	uint8_t dieId;
	uint8_t instance;
	uint8_t major;
	uint8_t minor;
	uint8_t revision;
	uint8_t subRevision;
	uint8_t variant;
	uint8_t baseAddressCount;
	uint64_t baseAddresses[kIpDiscoveryMaxBaseAddresses];
};

struct IpDiscoveryInfo {
	uint16_t binaryVersionMajor;
	uint16_t binaryVersionMinor;
	uint16_t tableVersion;
	uint16_t dieCount;
	uint16_t ipCount;
	bool baseAddresses64Bit;
	DiscoveredIp ips[kIpDiscoveryMaxEntries];
};

enum class IpDiscoveryStatus : uint8_t {
	Ok,
	InvalidArgument,
	TruncatedBinary,
	BadBinarySignature,
	UnsupportedBinaryVersion,
	InvalidBinarySize,
	BadBinaryChecksum,
	MissingTable,
	InvalidTableRange,
	BadTableSignature,
	UnsupportedTableVersion,
	BadTableChecksum,
	InvalidDieCount,
	InvalidDieOffset,
	InvalidDieId,
	TruncatedIpRecord,
	InvalidIpRecord,
	TooManyEntries
};

IpDiscoveryStatus ParseIpDiscoveryV4(const uint8_t* binary,
	size_t binarySize, IpDiscoveryInfo* result);

bool FindDiscoveredIp(const IpDiscoveryInfo& info, uint16_t hardwareId,
	uint8_t dieId, uint8_t instance, DiscoveredIp* result);

// Linux maps the logical DCE_HWIP block to the DMU hardware ID.
static const uint16_t kDcn401DisplayHardwareId = 271;
static const uint16_t kMp0HardwareId = 255;
static const uint16_t kMmhubHardwareId = 34;
bool FindDcn401DisplayIp(const IpDiscoveryInfo& info, uint8_t dieId,
	uint8_t instance, DiscoveredIp* result);

enum class RegisterOffsetStatus : uint8_t {
	Ok,
	InvalidArgument,
	DisplayIpNotFound,
	NoBaseAddresses,
	BufferTooSmall
};

// Normalizes the discovered DMU/DCE base-address array into the 32-bit
// dword offsets consumed by DCN register BASE_IDX macros.
RegisterOffsetStatus BuildDcn401RegisterOffsets(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t instance, uint32_t* offsets,
	size_t offsetCapacity, size_t* offsetCount);

enum class Mp0RegisterBaseStatus : uint8_t {
	Ok,
	InvalidArgument,
	Mp0IpNotFound,
	NoBaseAddresses,
	InvalidBaseAddress
};

// Returns the normalized MP0 base in dword units, matching Linux's
// reg_offset[MP0_HWIP][instance][BASE_IDX] initialization.
enum class MmhubRegisterBaseStatus : uint8_t {
	Ok,
	InvalidArgument,
	MmhubIpNotFound,
	NoBaseAddresses,
	InsufficientBaseAddresses,
	InvalidBaseAddress
};

// MMHUB 4.2.0 framebuffer registers use BASE_IDX 2 in the generated
// mmhub_4_2_0_offset.h register definitions.
MmhubRegisterBaseStatus BuildMmhubRegisterBaseOffset(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t instance, uint32_t* baseOffset);

Mp0RegisterBaseStatus BuildMp0RegisterBaseOffset(const IpDiscoveryInfo& info,
	uint8_t dieId, uint8_t instance, uint32_t* baseOffset);

} // namespace amdgpu_rdna4

#endif
