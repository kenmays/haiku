#include "../kernel/device_probe_info.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

int
main()
{
	Rdna4DeviceInfo info = {};
	assert(BuildRdna4ProbeDeviceInfo(0x1002, 0x7550, 0x1da2, 0x7550,
		true, &info) == DeviceProbeInfoStatus::Ok);
	assert(info.header.magic == RDNA4_ABI_MAGIC);
	assert(info.header.struct_size == sizeof(info));
	assert(info.header.major_version == RDNA4_ABI_MAJOR);
	assert((info.header.flags & RDNA4_ABI_FLAG_PROBE_ONLY) != 0);
	assert((info.header.flags & RDNA4_ABI_FLAG_REGISTER_BAR_VALID) != 0);
	assert(info.pci_vendor_id == 0x1002 && info.pci_device_id == 0x7550);
	assert(info.pci_subsystem_vendor_id == 0x1da2);
	assert(info.pci_subsystem_device_id == 0x7550);
	assert(info.asic_family == RDNA4_ASIC_NAVI48);
	assert(info.gfx_ip_version == 0x1201);
	assert(info.display_ip_version == 0);
	assert(info.capabilities == 0 && info.vram_size_bytes == 0);
	assert(info.display_head_count == 0);

	assert(BuildRdna4ProbeDeviceInfo(0x1002, 0x7590, 0, 0,
		false, &info) == DeviceProbeInfoStatus::Ok);
	assert(info.asic_family == RDNA4_ASIC_NAVI44);
	assert(info.gfx_ip_version == 0x1200);
	assert((info.header.flags & RDNA4_ABI_FLAG_PROBE_ONLY) != 0);
	assert((info.header.flags & RDNA4_ABI_FLAG_REGISTER_BAR_VALID) == 0);

	Rdna4DeviceInfo unchanged = info;
	assert(BuildRdna4ProbeDeviceInfo(0x1234, 0x7550, 0, 0,
		false, &info) == DeviceProbeInfoStatus::UnsupportedDevice);
	assert(memcmp(&info, &unchanged, sizeof(info)) == 0);
	assert(BuildRdna4ProbeDeviceInfo(0x1002, 0x7550, 0, 0,
		false, nullptr) == DeviceProbeInfoStatus::InvalidArgument);

	return 0;
}
