#include "../kernel/device_abi.h"

#include <assert.h>
#include <stddef.h>

static_assert(sizeof(Rdna4HardwareState) == 32,
	"RDNA4 hardware state ABI size changed");
static_assert(sizeof(Rdna4TmrSnapshot) == 56,
	"RDNA4 TMR snapshot ABI size changed");
static_assert(offsetof(Rdna4TmrSnapshot, vram_size_bytes) == 32,
	"RDNA4 TMR snapshot field offset changed");
static_assert(sizeof(Rdna4PspFirmwareRequest) == 32,
	"RDNA4 PSP firmware request ABI size changed");
static_assert(offsetof(Rdna4PspFirmwareRequest, die_id) == 16,
	"RDNA4 PSP firmware request field offset changed");
#include <string.h>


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

	Rdna4SharedInfo shared = {};
	shared.header.magic = RDNA4_ABI_MAGIC;
	shared.header.struct_size = sizeof(shared);
	shared.header.major_version = RDNA4_ABI_MAJOR;
	shared.header.minor_version = RDNA4_ABI_MINOR;
	shared.framebuffer.area_id = 42;
	shared.framebuffer.width = 3840;
	shared.framebuffer.height = 2160;
	shared.framebuffer.bytes_per_row = 15360;
	shared.framebuffer.color_space = 0x0008;
	shared.framebuffer.flags = RDNA4_FB_SCANOUT | RDNA4_FB_CPU_MAPPABLE;
	shared.framebuffer.size_bytes = 33177600;
	assert(ValidateRdna4AbiHeader(&shared.header, sizeof(shared),
		sizeof(Rdna4AbiHeader), sizeof(shared)) == Rdna4AbiStatus::Ok);

	Rdna4HardwareState hardwareState = {};
	hardwareState.header.magic = RDNA4_ABI_MAGIC;
	hardwareState.header.struct_size = sizeof(hardwareState);
	hardwareState.header.major_version = RDNA4_ABI_MAJOR;
	hardwareState.header.minor_version = RDNA4_ABI_MINOR;
	hardwareState.flags = RDNA4_HW_STATE_PCI_RESERVED
		| RDNA4_HW_STATE_MMIO_MAPPED;
	assert(ValidateRdna4AbiHeader(&hardwareState.header,
		sizeof(hardwareState), sizeof(Rdna4AbiHeader),
		sizeof(hardwareState)) == Rdna4AbiStatus::Ok);

	Rdna4PspFirmwareRequest pspRequest = {};
	pspRequest.header.magic = RDNA4_ABI_MAGIC;
	pspRequest.header.struct_size = sizeof(pspRequest);
	pspRequest.header.major_version = RDNA4_ABI_MAJOR;
	pspRequest.header.minor_version = RDNA4_ABI_MINOR;
	pspRequest.die_id = 0;
	pspRequest.mp0_instance = 0;
	assert(ValidateRdna4AbiHeader(&pspRequest.header,
		sizeof(pspRequest), sizeof(Rdna4PspFirmwareRequest),
		sizeof(Rdna4PspFirmwareRequest)) == Rdna4AbiStatus::Ok);

	Rdna4PspFirmwareRequest invalidPspRequest = pspRequest;
	invalidPspRequest.header.struct_size = sizeof(Rdna4AbiHeader);
	assert(ValidateRdna4AbiHeader(&invalidPspRequest.header,
		sizeof(invalidPspRequest), sizeof(Rdna4PspFirmwareRequest),
		sizeof(Rdna4PspFirmwareRequest)) == Rdna4AbiStatus::Truncated);

	Rdna4TmrSnapshot tmrSnapshot = {};
	tmrSnapshot.header.magic = RDNA4_ABI_MAGIC;
	tmrSnapshot.header.struct_size = sizeof(tmrSnapshot);
	tmrSnapshot.header.major_version = RDNA4_ABI_MAJOR;
	tmrSnapshot.header.minor_version = RDNA4_ABI_MINOR;
	tmrSnapshot.flags = RDNA4_TMR_SNAPSHOT_IFWI_READY;
	tmrSnapshot.vram_size_bytes = 16ULL * 1024 * 1024 * 1024;
	assert(ValidateRdna4AbiHeader(&tmrSnapshot.header,
		sizeof(tmrSnapshot), sizeof(Rdna4AbiHeader),
		sizeof(tmrSnapshot)) == Rdna4AbiStatus::Ok);

	// A v0 client can supply the prefix that existed before the framebuffer
	// descriptor was appended; a v1 client must supply the complete v1 size.
	Rdna4AbiHeader oldHeader = shared.header;
	oldHeader.minor_version = 0;
	oldHeader.struct_size = offsetof(Rdna4SharedInfo, framebuffer);
	assert(ValidateRdna4AbiHeader(&oldHeader, sizeof(shared),
		offsetof(Rdna4SharedInfo, framebuffer), sizeof(shared))
		== Rdna4AbiStatus::Ok);
	oldHeader.minor_version = RDNA4_ABI_MINOR;
	assert(ValidateRdna4AbiHeader(&oldHeader, sizeof(shared),
		offsetof(Rdna4SharedInfo, framebuffer), sizeof(shared))
		== Rdna4AbiStatus::UnsupportedSize);

	assert(ValidateRdna4AbiHeader(nullptr, sizeof(info),
		sizeof(Rdna4AbiHeader), sizeof(info))
		== Rdna4AbiStatus::InvalidArgument);
	return 0;
}
