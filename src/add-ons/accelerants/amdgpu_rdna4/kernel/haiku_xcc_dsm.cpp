#include "haiku_xcc_dsm.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace amdgpu_rdna4 {

static_assert(sizeof(acpi_object_type) == sizeof(XccAcpiExternalObject),
	"Haiku ACPI object layout must match the bounded parser ABI");
static_assert(offsetof(acpi_object_type, buffer.buffer)
	== offsetof(XccAcpiExternalObject, buffer.buffer),
	"Haiku ACPI buffer pointer offset mismatch");
static_assert(offsetof(acpi_object_type, package.objects)
	== offsetof(XccAcpiExternalObject, package.objects),
	"Haiku ACPI package pointer offset mismatch");

namespace {

static const uint8_t kAmdXccDsmUuid[16] = {
	0xd5, 0xf5, 0x67, 0x82, 0x56, 0xa5, 0xf2, 0x44,
	0xb8, 0xb4, 0x45, 0x56, 0x2e, 0x8c, 0x5b, 0xec
};
static const uint32_t kXccHidStart = 3000;
static const uint32_t kXccHidCount = 24;
static const size_t kDsmOutputCapacity = 4096;


status_t
EvaluateXccDsm(acpi_module_info* acpi, acpi_handle handle,
	uint32_t function, void* output, size_t* outputLength)
{
	if (acpi == NULL || acpi->evaluate_method == NULL || handle == NULL
		|| output == NULL || outputLength == NULL) {
		return B_BAD_VALUE;
	}

	acpi_object_type arguments[4] = {};
	arguments[0].buffer.object_type = ACPI_TYPE_BUFFER;
	arguments[0].buffer.length = sizeof(kAmdXccDsmUuid);
	arguments[0].buffer.buffer = (void*)kAmdXccDsmUuid;
	arguments[1].integer.object_type = ACPI_TYPE_INTEGER;
	arguments[1].integer.integer = 0;
	arguments[2].integer.object_type = ACPI_TYPE_INTEGER;
	arguments[2].integer.integer = function;
	arguments[3].package.object_type = ACPI_TYPE_PACKAGE;
	arguments[3].package.count = 0;
	arguments[3].package.objects = NULL;
	acpi_objects args = {4, arguments};

	acpi_data result = {*outputLength, output};
	status_t status = acpi->evaluate_method(handle, "_DSM", &args, &result);
	if (status != B_OK)
		return status;
	if (result.length > *outputLength
		|| result.length < sizeof(XccAcpiExternalObject)) {
		return B_BAD_DATA;
	}
	*outputLength = result.length;
	return B_OK;
}


status_t
EvaluateInteger(acpi_module_info* acpi, acpi_handle handle,
	uint32_t function, uint64_t* value)
{
	alignas(8) uint8_t output[kDsmOutputCapacity];
	size_t length = sizeof(output);
	status_t status = EvaluateXccDsm(acpi, handle, function, output, &length);
	if (status != B_OK)
		return status;
	return ParseXccDsmInteger(output, length, value) == XccDsmStatus::Ok
		? B_OK : B_BAD_DATA;
}

} // anonymous namespace


status_t
QueryXccTmr(acpi_module_info* acpi, uint16_t pciDomain, uint8_t pciBus,
	uint8_t pciDevice, uint8_t pciFunction, XccTmrInfo* info)
{
	if (acpi == NULL || info == NULL || acpi->get_device == NULL
		|| acpi->get_handle == NULL || acpi->evaluate_method == NULL
		|| pciDevice > 31 || pciFunction > 7) {
		return B_BAD_VALUE;
	}

	bool found = false;
	XccTmrInfo matchedTmr = {};
	for (uint32_t index = 0; index < kXccHidCount; ++index) {
		char hid[16];
		char path[256];
		snprintf(hid, sizeof(hid), "AMD%u", kXccHidStart + index);
		status_t status = acpi->get_device(hid, 0, path, sizeof(path));
		if (status == B_ENTRY_NOT_FOUND)
			break;
		if (status != B_OK)
			return status;

		acpi_handle handle = NULL;
		status = acpi->get_handle(NULL, path, &handle);
		if (status != B_OK || handle == NULL)
			continue;

		uint64_t functionCount = 0;
		if (EvaluateInteger(acpi, handle, 0, &functionCount) != B_OK
			|| functionCount != 5) {
			continue;
		}

		uint64_t mapping = 0;
		if (EvaluateInteger(acpi, handle, 4, &mapping) != B_OK)
			continue;
		XccPciIdentity identity = {};
		if (DecodeXccPciMapping(mapping, &identity) != XccDsmStatus::Ok)
			continue;
		if (identity.domain != pciDomain || identity.bus != pciBus
			|| identity.device != pciDevice
			|| identity.function != pciFunction) {
			continue;
		}

		alignas(8) uint8_t output[kDsmOutputCapacity];
		size_t length = sizeof(output);
		status = EvaluateXccDsm(acpi, handle, 5, output, &length);
		if (status != B_OK)
			return B_BAD_DATA;

		XccTmrInfo tmr = {};
		if (ParseXccTmrPackage(output, length, &tmr)
				!= XccDsmStatus::Ok
			|| !IsValidXccTmrRange(tmr, 64)) {
			return B_BAD_DATA;
		}
		if (found && (matchedTmr.base != tmr.base
			|| matchedTmr.size != tmr.size)) {
			return B_BAD_DATA;
		}
		matchedTmr = tmr;
		found = true;
	}

	if (!found)
		return B_ENTRY_NOT_FOUND;
	*info = matchedTmr;
	return B_OK;
}

} // namespace amdgpu_rdna4
