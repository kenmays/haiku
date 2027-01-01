#include "../kernel/xcc_dsm.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

int
main()
{
	alignas(8) uint8_t integerBuffer[sizeof(XccAcpiExternalObject)] = {};
	XccAcpiExternalObject integer = {};
	integer.integer.objectType = kXccAcpiTypeInteger;
	integer.integer.value = 5;
	memcpy(integerBuffer, &integer, sizeof(integer));
	uint64_t value = 0;
	assert(ParseXccDsmInteger(integerBuffer, sizeof(integerBuffer), &value)
		== XccDsmStatus::Ok);
	assert(value == 5);
	assert(ParseXccDsmInteger(integerBuffer, sizeof(integerBuffer) - 1, &value)
		== XccDsmStatus::TruncatedObject);

	alignas(8) uint8_t packageBuffer[sizeof(XccAcpiExternalObject) * 3] = {};
	XccAcpiExternalObject* root
		= (XccAcpiExternalObject*)packageBuffer;
	XccAcpiExternalObject* elements = root + 1;
	root->package.objectType = kXccAcpiTypePackage;
	root->package.count = 2;
	root->package.objects = elements;
	elements[0].integer.objectType = kXccAcpiTypeInteger;
	elements[0].integer.value = 0x100000000ULL;
	elements[1].integer.objectType = kXccAcpiTypeInteger;
	elements[1].integer.value = 0x200000;
	XccTmrInfo info = {};
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::Ok);
	assert(info.base == 0x100000000ULL);
	assert(info.size == 0x200000);
	assert(IsValidXccTmrRange(info, 48));
	assert(!IsValidXccTmrRange(info, 32));

	// Wrong element type and short package must be rejected.
	elements[1].buffer.objectType = kXccAcpiTypeBuffer;
	elements[1].buffer.length = 0;
	elements[1].buffer.buffer = NULL;
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::InvalidObjectType);
	root->package.count = 1;
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::InvalidPackage);

	// A package element pointer outside the firmware output buffer is invalid.
	root->package.count = 2;
	root->package.objects = (const XccAcpiExternalObject*)(uintptr_t)0x1000;
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::InvalidPackage);

	// Reject base + size overflow and unaligned / zero ranges.
	root->package.objects = elements;
	elements[0].integer.objectType = kXccAcpiTypeInteger;
	elements[0].integer.value = UINT64_MAX - 0xfff;
	elements[1].integer.objectType = kXccAcpiTypeInteger;
	elements[1].integer.value = 0x2000;
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::InvalidTmrRange);
	info.base = 0x100000001ULL;
	info.size = 0x2000;
	assert(!IsValidXccTmrRange(info, 48));

	// Nested package pointers are recursively range-checked.
	root->package.count = 1;
	elements[0].package.objectType = kXccAcpiTypePackage;
	elements[0].package.count = 1;
	elements[0].package.objects = (const XccAcpiExternalObject*)(uintptr_t)0x2000;
	assert(ParseXccTmrPackage(packageBuffer, sizeof(packageBuffer), &info)
		== XccDsmStatus::InvalidPackage);

	XccPciIdentity pci = {};
	const uint64_t mapping = ((uint64_t)0x0000 << 16)
		| ((uint64_t)0x2a << 32) | ((uint64_t)0x03 << 40)
		| ((uint64_t)0x5a5a << 48);
	assert(DecodeXccPciMapping(mapping, &pci) == XccDsmStatus::Ok);
	assert(pci.domain == 0);
	assert(pci.bus == 0x5a);
	assert(pci.device == 0x0b);
	assert(pci.function == 2);
	assert(pci.physicalXccId == 0x2a);
	assert(pci.xcpNode == 3);

	return 0;
}
