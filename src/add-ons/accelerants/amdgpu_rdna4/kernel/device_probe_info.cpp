#include "device_probe_info.h"
#include "pci_ids.h"

namespace amdgpu_rdna4 {

DeviceProbeInfoStatus
BuildRdna4ProbeDeviceInfo(uint16_t vendorId, uint16_t deviceId,
	uint16_t subsystemVendorId, uint16_t subsystemDeviceId,
	bool registerBarValid, Rdna4DeviceInfo* result)
{
	if (result == nullptr)
		return DeviceProbeInfoStatus::InvalidArgument;

	const Rdna4PciId* pciId = FindRdna4PciId(vendorId, deviceId);
	if (pciId == nullptr)
		return DeviceProbeInfoStatus::UnsupportedDevice;

	Rdna4DeviceInfo info = {};
	info.header.magic = RDNA4_ABI_MAGIC;
	info.header.struct_size = sizeof(info);
	info.header.major_version = RDNA4_ABI_MAJOR;
	info.header.minor_version = RDNA4_ABI_MINOR;
	info.header.flags = RDNA4_ABI_FLAG_PROBE_ONLY;
	if (registerBarValid)
		info.header.flags |= RDNA4_ABI_FLAG_REGISTER_BAR_VALID;

	info.pci_vendor_id = vendorId;
	info.pci_device_id = deviceId;
	info.pci_subsystem_vendor_id = subsystemVendorId;
	info.pci_subsystem_device_id = subsystemDeviceId;
	info.asic_family = pciId->asic == Rdna4PciAsic::Navi48
		? RDNA4_ASIC_NAVI48 : RDNA4_ASIC_NAVI44;
	info.gfx_ip_version = pciId->asic == Rdna4PciAsic::Navi48
		? 0x1201 : 0x1200;
	// Display IP, VRAM size, heads and capabilities are deliberately zero
	// until hardware initialization and discovery have succeeded.
	*result = info;
	return DeviceProbeInfoStatus::Ok;
}

} // namespace amdgpu_rdna4
