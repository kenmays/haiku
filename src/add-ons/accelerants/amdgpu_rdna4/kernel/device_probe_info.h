/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Builds the versioned, probe-only device information response.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DEVICE_PROBE_INFO_H
#define HAIKU_AMDGPU_RDNA4_DEVICE_PROBE_INFO_H

#include "device_abi.h"

namespace amdgpu_rdna4 {

enum class DeviceProbeInfoStatus : uint8_t {
	Ok,
	InvalidArgument,
	UnsupportedDevice
};

DeviceProbeInfoStatus BuildRdna4ProbeDeviceInfo(uint16_t vendorId,
	uint16_t deviceId, uint16_t subsystemVendorId,
	uint16_t subsystemDeviceId, bool registerBarValid,
	Rdna4DeviceInfo* result);

} // namespace amdgpu_rdna4

#endif
