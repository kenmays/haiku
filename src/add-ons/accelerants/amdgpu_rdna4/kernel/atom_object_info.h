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

struct AtomDisplayObjectInfo {
	uint8_t tableMajorVersion;
	uint8_t tableMinorVersion;
	uint16_t tableSize;
	uint16_t supportedDevices;
	uint8_t pathCount;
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

} // namespace amdgpu_rdna4

#endif
