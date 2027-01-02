#include "pci_resources.h"

namespace amdgpu_rdna4 {

PciResourceStatus
GetDcn401RegisterBar(const PciBarResource* bars, size_t barCount,
	Dcn401RegisterBar* result)
{
	if (bars == nullptr || result == nullptr)
		return PciResourceStatus::InvalidArgument;
	if (barCount <= 5)
		return PciResourceStatus::MissingResource;

	// A 64-bit BAR4 consumes BAR5 as its upper half, so BAR5 is not
	// an independent register resource in that configuration.
	if ((bars[4].flags & PCI_BAR_64BIT) != 0)
		return PciResourceStatus::InvalidBarWidth;

	const PciBarResource& bar = bars[5];
	if ((bar.flags & PCI_BAR_IO) != 0
		|| (bar.flags & PCI_BAR_MEMORY) == 0) {
		return PciResourceStatus::NotMemory;
	}
	if ((bar.flags & PCI_BAR_64BIT) != 0)
		return PciResourceStatus::InvalidBarWidth;
	if (bar.base == 0 || bar.size < sizeof(uint32_t))
		return PciResourceStatus::MissingResource;
	if ((bar.base & (sizeof(uint32_t) - 1)) != 0
		|| (bar.size & (sizeof(uint32_t) - 1)) != 0) {
		return PciResourceStatus::InvalidAlignment;
	}
	if (bar.base > UINT64_MAX - bar.size)
		return PciResourceStatus::AddressOverflow;

	Dcn401RegisterBar validated = {};
	validated.barIndex = 5;
	validated.physicalBase = bar.base;
	validated.size = bar.size;
	validated.prefetchable = (bar.flags & PCI_BAR_PREFETCHABLE) != 0;
	*result = validated;
	return PciResourceStatus::Ok;
}

uint16_t
RestorePciMemoryDecodeBit(uint16_t currentCommand, uint16_t originalCommand)
{
	static const uint16_t kMemoryDecodeEnable = 1U << 1;
	return (currentCommand & ~kMemoryDecodeEnable)
		| (originalCommand & kMemoryDecodeEnable);
}

} // namespace amdgpu_rdna4

