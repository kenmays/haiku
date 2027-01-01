#include "xcc_dsm.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

namespace amdgpu_rdna4 {

namespace {

struct ValidationState {
	uintptr_t begin;
	size_t length;
	size_t objectCount;
};

bool
Contains(const ValidationState& state, const void* pointer, size_t size)
{
	if (pointer == NULL)
		return size == 0;
	const uintptr_t address = (uintptr_t)pointer;
	if (address < state.begin)
		return false;
	const uintptr_t offset = address - state.begin;
	return offset <= state.length && size <= state.length - offset;
}

bool
ValidateObject(ValidationState& state,
	const XccAcpiExternalObject* object, uint32_t depth)
{
	if (depth > kXccDsmMaxDepth
		|| !Contains(state, object, sizeof(XccAcpiExternalObject))
		|| ((uintptr_t)object % alignof(XccAcpiExternalObject)) != 0) {
		return false;
	}
	if (++state.objectCount > kXccDsmMaxObjects)
		return false;

	XccAcpiExternalObject value;
	memcpy(&value, object, sizeof(value));
	switch (value.objectType) {
		case kXccAcpiTypeInteger:
			return true;
		case kXccAcpiTypeString:
			return Contains(state, value.string.string,
				value.string.length);
		case kXccAcpiTypeBuffer:
			return Contains(state, value.buffer.buffer,
				value.buffer.length);
		case kXccAcpiTypePackage:
		{
			if (value.package.count > kXccDsmMaxPackageElements
				|| value.package.count > SIZE_MAX
					/ sizeof(XccAcpiExternalObject)) {
				return false;
			}
			if (value.package.count == 0)
				return value.package.objects == NULL
					|| Contains(state, value.package.objects, 0);
			if (!Contains(state, value.package.objects,
					value.package.count * sizeof(XccAcpiExternalObject))
				|| ((uintptr_t)value.package.objects
					% alignof(XccAcpiExternalObject)) != 0) {
				return false;
			}
			for (uint32_t i = 0; i < value.package.count; ++i) {
				if (!ValidateObject(state, &value.package.objects[i],
						depth + 1)) {
					return false;
				}
			}
			return true;
		}
		default:
			return false;
	}
}

XccDsmStatus
ValidateRoot(const void* buffer, size_t length,
	XccAcpiExternalObject* root, ValidationState* state)
{
	if (buffer == NULL || root == NULL || state == NULL)
		return XccDsmStatus::InvalidArgument;
	if (length < sizeof(XccAcpiExternalObject))
		return XccDsmStatus::TruncatedObject;
	state->begin = (uintptr_t)buffer;
	state->length = length;
	state->objectCount = 0;
	if (((uintptr_t)buffer % alignof(XccAcpiExternalObject)) != 0)
		return XccDsmStatus::InvalidPointer;
	memcpy(root, buffer, sizeof(*root));
	if (!ValidateObject(*state,
			(const XccAcpiExternalObject*)buffer, 0)) {
		if (state->objectCount > kXccDsmMaxObjects)
			return XccDsmStatus::TooManyObjects;
		if (root->objectType == kXccAcpiTypePackage)
			return XccDsmStatus::InvalidPackage;
		return XccDsmStatus::InvalidPointer;
	}
	return XccDsmStatus::Ok;
}

} // anonymous namespace


XccDsmStatus
ParseXccDsmInteger(const void* buffer, size_t length, uint64_t* value)
{
	if (value == NULL)
		return XccDsmStatus::InvalidArgument;
	XccAcpiExternalObject root;
	ValidationState state = {};
	XccDsmStatus status = ValidateRoot(buffer, length, &root, &state);
	if (status != XccDsmStatus::Ok)
		return status;
	if (root.objectType != kXccAcpiTypeInteger)
		return XccDsmStatus::InvalidObjectType;
	*value = root.integer.value;
	return XccDsmStatus::Ok;
}


XccDsmStatus
ParseXccTmrPackage(const void* buffer, size_t length, XccTmrInfo* info)
{
	if (info == NULL)
		return XccDsmStatus::InvalidArgument;
	XccAcpiExternalObject root;
	ValidationState state = {};
	XccDsmStatus status = ValidateRoot(buffer, length, &root, &state);
	if (status != XccDsmStatus::Ok)
		return status;
	if (root.objectType != kXccAcpiTypePackage)
		return XccDsmStatus::InvalidObjectType;
	if (root.package.count < 2 || root.package.objects == NULL)
		return XccDsmStatus::InvalidPackage;

	XccAcpiExternalObject base;
	XccAcpiExternalObject size;
	memcpy(&base, &root.package.objects[0], sizeof(base));
	memcpy(&size, &root.package.objects[1], sizeof(size));
	if (base.objectType != kXccAcpiTypeInteger
		|| size.objectType != kXccAcpiTypeInteger) {
		return XccDsmStatus::InvalidObjectType;
	}
	XccTmrInfo parsed = {base.integer.value, size.integer.value};
	if (parsed.base == 0 || parsed.size == 0
		|| parsed.base > UINT64_MAX - parsed.size
		|| (parsed.base & 0xfff) != 0 || (parsed.size & 0xfff) != 0) {
		return XccDsmStatus::InvalidTmrRange;
	}
	*info = parsed;
	return XccDsmStatus::Ok;
}


XccDsmStatus
DecodeXccPciMapping(uint64_t mapping, XccPciIdentity* identity)
{
	if (identity == NULL)
		return XccDsmStatus::InvalidArgument;
	const uint16_t busDeviceFunction = (uint16_t)(mapping >> 48);
	const uint8_t device = (busDeviceFunction >> 3) & 0x1f;
	const uint8_t function = busDeviceFunction & 0x7;
	const uint8_t reserved = busDeviceFunction & 0x00c0;
	if (reserved != 0)
		return XccDsmStatus::InvalidInteger;

	XccPciIdentity parsed = {};
	parsed.domain = (uint16_t)(mapping >> 16);
	parsed.bus = (uint8_t)(busDeviceFunction >> 8);
	parsed.device = device;
	parsed.function = function;
	parsed.physicalXccId = (uint8_t)(mapping >> 32);
	parsed.xcpNode = (uint8_t)(mapping >> 40);
	*identity = parsed;
	return XccDsmStatus::Ok;
}


bool
IsValidXccTmrRange(const XccTmrInfo& info, uint8_t physicalAddressBits)
{
	if (physicalAddressBits == 0 || physicalAddressBits > 64
		|| info.base == 0 || info.size == 0
		|| info.base > UINT64_MAX - info.size
		|| (info.base & 0xfff) != 0 || (info.size & 0xfff) != 0) {
		return false;
	}
	if (physicalAddressBits == 64)
		return true;
	const uint64_t limit = (uint64_t)1 << physicalAddressBits;
	return info.base < limit && info.size <= limit - info.base;
}

} // namespace amdgpu_rdna4
