/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * RDNA4 PCI identification. ASIC identification is not display qualification.
 */
#ifndef HAIKU_AMDGPU_RDNA4_PCI_IDS_H
#define HAIKU_AMDGPU_RDNA4_PCI_IDS_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint16_t kAmdPciVendorId = 0x1002;

enum class Rdna4PciAsic : uint8_t {
	Unknown,
	Navi44,
	Navi48
};

enum Rdna4PciFlags : uint32_t {
	RDNA4_PCI_PROBE_ONLY = 1U << 0,
	RDNA4_PCI_DISPLAY_CANDIDATE = 1U << 1
};

struct Rdna4PciId {
	uint16_t vendorId;
	uint16_t deviceId;
	Rdna4PciAsic asic;
	uint32_t flags;
	const char* name;
};

const Rdna4PciId* FindRdna4PciId(uint16_t vendorId, uint16_t deviceId);
const Rdna4PciId* Rdna4PciIdAt(size_t index);
size_t Rdna4PciIdCount();

// True only for the currently qualified Navi48 display candidate. Probe-only
// ASIC IDs must never be allowed to acquire BAR/MMIO or read hardware state.
bool IsRdna4DisplayQualified(const Rdna4PciId* pciId);

} // namespace amdgpu_rdna4

#endif
