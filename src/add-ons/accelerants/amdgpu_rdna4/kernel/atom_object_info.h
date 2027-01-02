/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Bounds-checked ATOMBIOS display-object-info table parser.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOM_OBJECT_INFO_H
#define HAIKU_AMDGPU_RDNA4_ATOM_OBJECT_INFO_H

#include "atombios_topology.h"

namespace amdgpu_rdna4 {

static const size_t kAtomDisplayObjectInfoHeaderSize = 8;
static const size_t kAtomDisplayObjectPathSize = 16;
static const size_t kAtomDisplayObjectInfoMaxPaths = 64;
static const size_t kAtomObjectRecordMaxCount = 64;
static const uint8_t kAtomRecordEndType = 0xff;
static const uint8_t kAtomConnectorHpdPinLutRecordType = 16;
static const uint8_t kAtomConnectorAuxDdcLutRecordType = 17;
static const uint8_t kAtomEncoderCapsRecordType = 20;

struct AtomDisplayObjectInfo {
	uint8_t tableMajorVersion;
	uint8_t tableMinorVersion;
	uint16_t tableSize;
	uint16_t supportedDevices;
	uint8_t pathCount;
	uint16_t recordAreaOffset;
	AtomDisplayPath paths[kAtomDisplayObjectInfoMaxPaths];
};

enum class AtomObjectInfoStatus : uint8_t {
	Ok,
	InvalidArgument,
	TruncatedHeader,
	InvalidTableSize,
	UnsupportedTableVersion,
	TooManyPaths,
	TruncatedPathArray,
	InvalidDisplayObjectId,
	InvalidPathRecord,
	InvalidRecordOffset
};

// Parse display_object_info_table_v1_4 (path v2) and v1_5 (path v3).
// tableOffset is the absolute byte offset of the ATOM table in the BIOS
// image. Record offsets retained in AtomDisplayPath remain table-relative.
AtomObjectInfoStatus ParseAtomDisplayObjectInfo(const uint8_t* biosImage,
	size_t biosSize, size_t tableOffset, AtomDisplayObjectInfo* result);


struct AtomObjectRecordView {
	uint16_t offset;
	uint8_t type;
	uint8_t size;
};

struct AtomConnectorLut {
	uint8_t map[8];
};

struct AtomEncoderCapabilities {
	uint32_t flags;
};

struct AtomConnectorI2cInfo {
	uint8_t i2cId;
	uint8_t slaveAddress;
};

struct AtomI2cIdConfig {
	uint8_t rawId;
	bool present;
	bool hardwareCapable;
	uint8_t hardwareEngineId;
	uint8_t lineMux;
	uint8_t softwareI2cId;
};

struct AtomConnectorHpdInfo {
	uint8_t pinId;
	uint8_t pluginPinState;
};

enum class AtomObjectRecordStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidRecordOffset,
	TruncatedRecordHeader,
	InvalidRecordSize,
	RecordTooSmall,
	RecordNotFound,
	TooManyRecords,
	CapabilityRecordUnavailable
};

// Find a typed record in a path's record list. recordAreaOffset is the
// validated end of the display-path array from AtomDisplayObjectInfo.
AtomObjectRecordStatus FindAtomObjectRecord(const uint8_t* table,
	size_t tableSize, uint16_t recordAreaOffset, uint16_t recordOffset,
	uint8_t recordType, uint8_t minimumRecordSize,
	AtomObjectRecordView* result);

void DecodeAtomI2cIdConfig(uint8_t rawI2cId, AtomI2cIdConfig* result);

AtomObjectRecordStatus DecodeAtomConnectorI2cInfo(const uint8_t* table,
	size_t tableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomDisplayPath& path, AtomConnectorI2cInfo* result);

AtomObjectRecordStatus DecodeAtomConnectorHpdInfo(const uint8_t* table,
	size_t tableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomDisplayPath& path, AtomConnectorHpdInfo* result);

AtomObjectRecordStatus DecodeAtomConnectorLut(const uint8_t* table,
	size_t tableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomDisplayPath& path, uint8_t recordType,
	AtomConnectorLut* result);

AtomObjectRecordStatus DecodeAtomEncoderCapabilities(const uint8_t* table,
	size_t tableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomDisplayPath& path, uint16_t encoderObjectId,
	AtomEncoderCapabilities* result);

} // namespace amdgpu_rdna4

#endif
