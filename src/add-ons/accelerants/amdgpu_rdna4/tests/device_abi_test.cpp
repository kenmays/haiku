#include "../kernel/device_abi.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

int
main()
{
	Rdna4DeviceInfo info = {};
	info.header.magic = RDNA4_ABI_MAGIC;
	info.header.struct_size = sizeof(info);
	info.header.major_version = RDNA4_ABI_MAJOR;
	info.header.minor_version = RDNA4_ABI_MINOR;
	info.pci_vendor_id = 0x1002;
	info.pci_device_id = 0x7550;
	info.asic_family = RDNA4_ASIC_NAVI48;
	info.capabilities = RDNA4_CAP_DISPLAY | RDNA4_CAP_CPU_2D_FALLBACK;

	assert(ValidateRdna4AbiHeader(&info.header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info)) == Rdna4AbiStatus::Ok);

	Rdna4AbiHeader header = info.header;
	header.magic = 0;
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info)) == Rdna4AbiStatus::BadMagic);

	header = info.header;
	header.major_version++;
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info))
		== Rdna4AbiStatus::UnsupportedMajor);

	header = info.header;
	header.struct_size = sizeof(Rdna4AbiHeader) - 1;
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info)) == Rdna4AbiStatus::Truncated);

	header = info.header;
	header.struct_size = sizeof(info) + 1;
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info)) == Rdna4AbiStatus::Truncated);

	header = info.header;
	header.minor_version++;
	header.struct_size = sizeof(Rdna4AbiHeader);
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info))
		== Rdna4AbiStatus::UnsupportedSize);

	header = info.header;
	header.minor_version++;
	header.struct_size = sizeof(info);
	assert(ValidateRdna4AbiHeader(&header, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info)) == Rdna4AbiStatus::Ok);

	assert(ValidateRdna4AbiHeader(nullptr, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info))
		== Rdna4AbiStatus::InvalidArgument);
	return 0;
}
