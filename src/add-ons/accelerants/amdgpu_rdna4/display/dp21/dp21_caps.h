/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable DisplayPort 2.1b UHBR capability decoding.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_CAPS_H
#define HAIKU_AMDGPU_RDNA4_DP21_CAPS_H

#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint32_t kDpcdUhbrSupportedRates = 0x2215;
static const uint32_t kDpcdUhbrTrainingAuxInterval = 0x2216;
static const uint32_t kDpcdCableAttributesUpdatedByDprx = 0x2217;

enum UhbrRate : uint8_t {
	Uhbr10 = 1 << 0,
	Uhbr13_5 = 1 << 1,
	Uhbr20 = 1 << 2
};

enum CableType : uint8_t {
	CableTypeUnknown = 0,
	CableTypePassive = 1,
	CableTypeLinearRedriver = 2,
	CableTypeRetimerActive = 3
};

struct Dp21SinkRegisters {
	uint8_t supportedRates;
	uint8_t trainingAuxInterval;
	uint8_t cableAttributes;
	bool cableAttributesRead;
};

struct Dp21Capabilities {
	uint8_t sinkRates;
	uint8_t cableRates;
	uint8_t usableRates;
	CableType cableType;
	uint8_t trainingAuxInterval;
};

enum class Dp21Status : uint8_t {
	Ok,
	InvalidArgument,
	NoUhbrRate
};

// Decode only normalized register bytes. AUX transport and DPCD reads are
// owned by the DP AUX backend. Unknown/unimplemented cable data imposes no
// additional restriction, but does not itself prove cable compliance.
Dp21Status DecodeDp21Capabilities(const Dp21SinkRegisters& registers,
	uint8_t sourceRates, Dp21Capabilities* capabilities);

uint64_t GetUhbrLineCodedCapacity(uint8_t rateMaskBit);

} // namespace amdgpu_rdna4

#endif
