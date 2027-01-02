/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Validates the AMDGPU register BAR resource before kernel mapping.
 */
#ifndef HAIKU_AMDGPU_RDNA4_PCI_RESOURCES_H
#define HAIKU_AMDGPU_RDNA4_PCI_RESOURCES_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

enum PciBarFlags : uint32_t {
	PCI_BAR_MEMORY = 1U << 0,
	PCI_BAR_IO = 1U << 1,
	PCI_BAR_64BIT = 1U << 2,
	PCI_BAR_PREFETCHABLE = 1U << 3
};

struct PciBarResource {
	uint64_t base;
	uint64_t size;
	uint32_t flags;
};

struct Dcn401RegisterBar {
	uint8_t barIndex;
	uint64_t physicalBase;
	uint64_t size;
	bool prefetchable;
};

enum class PciResourceStatus : uint8_t {
	Ok,
	InvalidArgument,
	NotMemory,
	MissingResource,
	InvalidAlignment,
	AddressOverflow,
	InvalidBarWidth
};

// Linux AMDGPU maps the register aperture from PCI resource 5 for modern
// ASICs (Bonaire and newer). RDNA4/DCN401 therefore uses BAR5, not BAR0.
// The caller translates Haiku pci_info BAR data into these descriptors.
PciResourceStatus GetDcn401RegisterBar(const PciBarResource* bars,
	size_t barCount, Dcn401RegisterBar* result);

// Restore only the PCI memory-decode bit changed by this driver, preserving
// bus-master and unrelated command-register state owned by other components.
uint16_t RestorePciMemoryDecodeBit(uint16_t currentCommand,
	uint16_t originalCommand);

} // namespace amdgpu_rdna4

#endif
