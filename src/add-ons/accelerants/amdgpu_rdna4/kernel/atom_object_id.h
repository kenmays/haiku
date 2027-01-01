/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * AtomBIOS graphics object ID decoding and DCN401 transmitter mapping.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOM_OBJECT_ID_H
#define HAIKU_AMDGPU_RDNA4_ATOM_OBJECT_ID_H

#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint16_t kAtomObjectIdMask = 0x00ff;
static const uint16_t kAtomObjectEnumIdMask = 0x0700;
static const uint16_t kAtomObjectTypeMask = 0x7000;
static const uint16_t kAtomObjectReservedMask = 0x8800;
static const uint8_t kAtomObjectTypeEncoder = 0x02;

static const uint8_t kAtomEncoderObjectInternalUniphy = 0x1e;
static const uint8_t kAtomEncoderObjectInternalUniphy1 = 0x20;
static const uint8_t kAtomEncoderObjectInternalUniphy2 = 0x21;
static const uint8_t kAtomEncoderObjectInternalUniphy3 = 0x25;

struct AtomBiosObjectId {
	uint16_t raw;
	uint8_t objectType;
	uint8_t enumId;
	uint8_t objectId;
};

enum class AtomObjectIdStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidReservedBits,
	InvalidEnumId,
	NotEncoderObject,
	NotInternalEncoder,
	UnsupportedDcn401Transmitter
};

AtomObjectIdStatus DecodeAtomBiosObjectId(uint16_t rawObjectId,
	AtomBiosObjectId* result);

// Returns the DCN401 link encoder register-array index for the internal
// UNIPHY A-D mappings. E/F/G exist in the broader AtomBIOS namespace but
// are not present in the four-entry DCN401 link_enc_regs array.
AtomObjectIdStatus MapAtomInternalEncoderToDcn401Transmitter(
	const AtomBiosObjectId& objectId, uint8_t* transmitterIndex);

} // namespace amdgpu_rdna4

#endif
