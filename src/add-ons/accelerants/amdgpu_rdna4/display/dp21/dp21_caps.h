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

static const uint32_t kDpcdMainLinkChannelCoding = 0x006;
static const uint32_t kDpcdPhyRepeaterCount = 0xf0002;
static const uint8_t kDpCapAnsi128b132b = 1 << 1;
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

// ATOM_ENCODER_CAP_RECORD flags from the AtomBIOS interface.
// These are board/encoder qualification bits, not proof that the source PHY
// is initialized. Always intersect them with independently validated PHY
// capabilities before using the resulting rate mask.
static const uint32_t kAtomEncoderCapDp2 = 0x10;
static const uint32_t kAtomEncoderCapUhbr10 = 0x20;
static const uint32_t kAtomEncoderCapUhbr13_5 = 0x40;
static const uint32_t kAtomEncoderCapUhbr20 = 0x80;
static const uint32_t kAtomEncoderCapUsbC = 0x100;

struct Dp21SourceCapabilities {
	uint8_t boardRates;
	uint8_t usableRates;
	bool dp2Supported;
	bool usbCConnector;
};

void DecodeDp21SourceCapabilities(uint32_t atomEncoderCaps,
	uint8_t validatedPhyRates, Dp21SourceCapabilities* capabilities);

struct Dp21SinkRegisters {
	uint8_t channelCodingCapability;
	bool channelCodingCapabilityRead;
	uint8_t supportedRates;
	uint8_t trainingAuxInterval;
	uint8_t cableAttributes;
	bool cableAttributesRead;
	uint8_t lttprCount;
	bool lttprCountRead;
};

struct Dp21Capabilities {
	uint8_t sinkRates;
	uint8_t cableRates;
	uint8_t usableRates;
	CableType cableType;
	uint8_t trainingAuxInterval;
	uint8_t lttprCount;
};

enum class Dp21Status : uint8_t {
	Ok,
	InvalidArgument,
	NoUhbrRate,
	LttprUnsupported
};

// Decode only normalized register bytes. AUX transport and DPCD reads are
// owned by the DP AUX backend. Unknown/unimplemented cable data imposes no
// additional restriction, but does not itself prove cable compliance.
Dp21Status DecodeDp21Capabilities(const Dp21SinkRegisters& registers,
	uint8_t sourceRates, Dp21Capabilities* capabilities);

uint64_t GetUhbrLineCodedCapacity(uint8_t rateMaskBit);

} // namespace amdgpu_rdna4

#endif
