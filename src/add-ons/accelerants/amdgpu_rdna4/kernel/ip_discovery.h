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
	uint8_t instance;
	uint8_t major;
	uint8_t minor;
	uint8_t revision;
	uint8_t subRevision;
	uint8_t variant;
	uint8_t harvest;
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

} // namespace amdgpu_rdna4

#endif
