/*
 * Copyright 2026, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Validates AMD XCC ACPI _DSM external objects copied into caller storage.
 */
#ifndef HAIKU_AMDGPU_RDNA4_XCC_DSM_H
#define HAIKU_AMDGPU_RDNA4_XCC_DSM_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

enum class XccDsmStatus : uint8_t {
	Ok,
	InvalidArgument,
	TruncatedObject,
	InvalidObjectType,
	InvalidPointer,
	InvalidPackage,
	TooManyObjects,
	TooDeep,
	InvalidInteger,
	InvalidTmrRange
};

/*
 * This union deliberately mirrors Haiku's public acpi_object_type /
 * ACPICA ACPI_OBJECT external layout. Pointer fields in package and buffer
 * objects must point back into the supplied returned-buffer interval.
 */
union XccAcpiExternalObject {
	uint32_t objectType;
	struct {
		uint32_t objectType;
		uint64_t value;
	} integer;
	struct {
		uint32_t objectType;
		uint32_t length;
		const char* string;
	} string;
	struct {
		uint32_t objectType;
		uint32_t length;
		const void* buffer;
	} buffer;
	struct {
		uint32_t objectType;
		uint32_t count;
		const XccAcpiExternalObject* objects;
	} package;
	struct {
		uint32_t objectType;
		uint32_t cpuId;
		uint64_t pblkAddress;
		uint32_t pblkLength;
	} processor;
};

static const uint32_t kXccAcpiTypeInteger = 1;
static const uint32_t kXccAcpiTypeString = 2;
static const uint32_t kXccAcpiTypeBuffer = 3;
static const uint32_t kXccAcpiTypePackage = 4;
static const size_t kXccDsmMaxObjects = 256;
static const uint32_t kXccDsmMaxDepth = 8;
static const uint32_t kXccDsmMaxPackageElements = 64;

struct XccTmrInfo {
	uint64_t base;
	uint64_t size;
};

struct XccPciIdentity {
	uint16_t domain;
	uint8_t bus;
	uint8_t device;
	uint8_t function;
	uint8_t physicalXccId;
	uint8_t xcpNode;
};

XccDsmStatus ParseXccDsmInteger(const void* buffer, size_t length,
	uint64_t* value);
XccDsmStatus ParseXccTmrPackage(const void* buffer, size_t length,
	XccTmrInfo* info);
XccDsmStatus DecodeXccPciMapping(uint64_t mapping,
	XccPciIdentity* identity);
bool IsValidXccTmrRange(const XccTmrInfo& info, uint8_t physicalAddressBits);

} // namespace amdgpu_rdna4

#endif
