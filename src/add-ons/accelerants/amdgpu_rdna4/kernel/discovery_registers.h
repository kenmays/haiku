/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Navi48 global-register snapshot for AMDGPU IP Discovery TMR location setup.
 * Register indices are taken from Linux amdgpu_discovery.c.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DISCOVERY_REGISTERS_H
#define HAIKU_AMDGPU_RDNA4_DISCOVERY_REGISTERS_H

#include <stdint.h>

#include "discovery_tmr.h"
#include "ip_discovery.h"
#include "../display/dp21/dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

enum class Dcn401DiscoveryRegisterStatus : uint8_t {
	Ok,
	InvalidArgument,
	MmioError,
	InvalidVramSize,
	MmhubIpNotFound,
	UnsupportedMmhubVersion,
	InvalidMmhubBase
};

struct Dcn401DiscoveryTmrSnapshot {
	bool ifwiReady;
	uint64_t vramSizeBytes;
	uint32_t scratchSize;
	uint32_t scratchOffsetLow;
	uint32_t scratchOffsetHigh;
};

class Dcn401DiscoveryRegisterReader {
public:
	explicit Dcn401DiscoveryRegisterReader(Dcn401AuxMmioWindow& window);

	Dcn401DiscoveryRegisterStatus ReadTmrSnapshot(bool isVirtualFunction,
		uint32_t ifwiPollLimit, uint32_t pollDelayUs,
		Dcn401DiscoveryTmrSnapshot* snapshot);
	Dcn401DiscoveryRegisterStatus ReadMmhubVramBase(
		const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mmhubInstance,
		uint64_t* vramMcBase);
	Dcn401DiscoveryRegisterStatus ApplyTmrSnapshot(
		const Dcn401DiscoveryTmrSnapshot& snapshot,
		DiscoveryTmrInputs* inputs) const;

private:
	bool ReadRegister(uint32_t registerIndex, uint32_t* value);

	Dcn401AuxMmioWindow& fWindow;
};

} // namespace amdgpu_rdna4

#endif
