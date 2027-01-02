/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DP 2.1 UHBR sink capability acquisition over native AUX.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_CAPS_AUX_H
#define HAIKU_AMDGPU_RDNA4_DP21_CAPS_AUX_H

#include "dp21_caps.h"
#include "dp_aux.h"

namespace amdgpu_rdna4 {

enum class Dp21CapabilityReadStatus : uint8_t {
	Ok,
	InvalidArgument,
	AuxError,
	Unsupported,
	UnsupportedTopology
};

Dp21CapabilityReadStatus ReadDp21Capabilities(DpAuxChannel& aux,
	uint8_t sourceRates, Dp21Capabilities* capabilities);

} // namespace amdgpu_rdna4

#endif
