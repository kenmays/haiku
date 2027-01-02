/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DCN401 logical DDC/HPD GPIO register translation.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_GPIO_ROUTE_H
#define HAIKU_AMDGPU_RDNA4_DCN401_GPIO_ROUTE_H

#include "atom_connector_route.h"

namespace amdgpu_rdna4 {

// These are DCN register indices as used by AMD Display Core's REG() macros.
// They are NOT byte offsets. The Haiku MMIO backend must apply its documented
// register-index-to-byte-offset conversion before any access.
struct Dcn401GpioRegisterPin {
	uint32_t baseIndex;
	uint32_t registerIndex;
	uint32_t dataMask;
	uint32_t clockMask;
	uint32_t yRegisterIndex;
	uint32_t enableRegisterIndex;
	uint32_t maskRegisterIndex;
};

struct Dcn401GpioRouteRegisters {
	Dcn401GpioRegisterPin ddc;
	Dcn401GpioRegisterPin hpd;
	uint8_t ddcLine;
	uint8_t hpdSource;
};

enum class Dcn401GpioRouteStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidAuxChannel,
	InvalidHpdSource,
	InvalidBiosGpioIdentity
};

// Translates validated logical route selectors using the pinned DCN401
// generated register definitions. BIOS GPIO LUT register metadata is kept
// in AtomConnectorRouteInputs; it is not reinterpreted as a DCN MMIO offset.
Dcn401GpioRouteStatus BuildDcn401GpioRouteRegisters(
	const AtomConnectorRouteInputs& route, Dcn401GpioRouteRegisters* result);

} // namespace amdgpu_rdna4

#endif
