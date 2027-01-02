/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Validated AtomBIOS display-path to DCN401 route resolution.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOMBIOS_TOPOLOGY_H
#define HAIKU_AMDGPU_RDNA4_ATOMBIOS_TOPOLOGY_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

// Pinned DCN401 reference: four link-encoder registers are populated. AUX
// and HPD register arrays are declared with five slots, but only slots 0..3
// are initialized in dcn401_link_encoder_create(). Treat four as the usable
// maximum until a fifth register block is explicitly populated. AUX channels
// are one-based; transmitter and HPD selectors are zero-based.
static const uint8_t kDcn401LinkEncoderCount = 4;
static const uint8_t kDcn401AuxChannelCount = 4;
static const uint8_t kDcn401HpdSourceCount = 4;

// Normalized from atom_display_object_path_v2 or v3 according to the
// validated object-info table revision. Object IDs are not array indices.
// encoderObjectId is the first encoder in connector order; v2 may also carry
// an optional second encoder. Record offsets are relative to the object-info
// table base and must be range-checked by the raw table parser.
struct AtomDisplayPath {
	uint16_t displayObjectId;
	uint16_t encoderObjectId;
	uint16_t externalEncoderObjectId;
	uint16_t deviceTag;
	uint8_t priorityId;
	uint8_t pathLayoutVersion; // 2 for atom_display_object_path_v2, 3 for v3.
	uint16_t displayRecordOffset;
	uint16_t encoderRecordOffset;
	uint16_t externalEncoderRecordOffset; // Zero for path layout v3.
};

// A route is emitted only after the ATOMBIOS object/record parser has
// identified this object as an internal encoder and decoded its transmitter,
// AUX DDC, and HPD assignments. Do not synthesize these from object ID order.
struct AtomInternalEncoderRoute {
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t auxChannel; // One-based, matching DCN401 encoder construction.
	uint8_t hpdSource;
};

struct Dcn401ConnectorRoute {
	uint16_t connectorObjectId;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t auxChannel; // One-based.
	uint8_t hpdSource;
};

// Runtime resource-pool limits. These must come from validated DCN401
// resource capabilities, not from the static maximum register-array sizes.
struct Dcn401RoutingLimits {
	uint8_t transmitterCount;
	uint8_t auxChannelCount;
	uint8_t hpdSourceCount;
};

enum class AtomTopologyStatus : uint8_t {
	Ok,
	InvalidArgument,
	ConnectorNotFound,
	DuplicateConnectorPath,
	NoInternalEncoderRoute,
	AmbiguousInternalEncoderRoute,
	DuplicateEncoderRoute,
	InvalidPathRecord,
	InvalidResourceLimits,
	InvalidHardwareIndex
};

// Resolve by ATOMBIOS object ID, never by display-path array position.
// A route is accepted only when exactly one of the path's two encoder object
// IDs has a validated internal-encoder route.
AtomTopologyStatus ResolveDcn401ConnectorRoute(
	uint16_t connectorObjectId, const AtomDisplayPath* paths,
	size_t pathCount, const AtomInternalEncoderRoute* routes,
	size_t routeCount, const Dcn401RoutingLimits& limits,
	Dcn401ConnectorRoute* result);

} // namespace amdgpu_rdna4

#endif
