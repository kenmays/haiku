/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Decodes AMD early discovery bootstrap registers into TMR resolver inputs.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DISCOVERY_BOOTSTRAP_H
#define HAIKU_AMDGPU_RDNA4_DISCOVERY_BOOTSTRAP_H

#include "discovery_tmr.h"

namespace amdgpu_rdna4 {

struct DiscoveryBootstrapRegisters {
	uint32_t rccConfigMemsizeMb;
	uint32_t driverScratch0;
	uint32_t driverScratch1;
	uint32_t driverScratch2;
	bool ifwiReady;
};

enum class DiscoveryBootstrapStatus : uint8_t {
	Ok,
	InvalidArgument,
	IfwiNotReady,
	InvalidVramSize
};

DiscoveryBootstrapStatus BuildDiscoveryTmrInputs(
	const DiscoveryBootstrapRegisters& registers,
	bool defaultVramSignatureValid,
	DiscoveryTmrScratchAddressSpace scratchAddressSpace,
	bool systemMemoryTmrRangeReserved, bool hasAcpiTmr,
	uint64_t acpiTmrBase, uint64_t acpiTmrSize,
	DiscoveryTmrInputs* result);

} // namespace amdgpu_rdna4

#endif
