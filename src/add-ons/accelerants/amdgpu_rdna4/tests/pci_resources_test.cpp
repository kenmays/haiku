#include "../kernel/pci_resources.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	// Preserve bus-master and unrelated command bits while restoring the
	// original memory-decode state.
	assert(RestorePciMemoryDecodeBit(0x0007, 0x0001) == 0x0005);
	assert(RestorePciMemoryDecodeBit(0x0005, 0x0003) == 0x0007);

	PciBarResource bars[6] = {};
	bars[0] = {0x80000000ULL, 0x10000000ULL,
		PCI_BAR_MEMORY | PCI_BAR_PREFETCHABLE};
	bars[5] = {0x90000000ULL, 0x01000000ULL, PCI_BAR_MEMORY};

	Dcn401RegisterBar result = {};
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::Ok);
	assert(result.barIndex == 5);
	assert(result.physicalBase == 0x90000000ULL);
	assert(result.size == 0x01000000ULL);
	assert(!result.prefetchable);

	bars[5].flags |= PCI_BAR_PREFETCHABLE;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::Ok);
	assert(result.prefetchable);

	assert(GetDcn401RegisterBar(nullptr, 6, &result)
		== PciResourceStatus::InvalidArgument);
	assert(GetDcn401RegisterBar(bars, 6, nullptr)
		== PciResourceStatus::InvalidArgument);
	assert(GetDcn401RegisterBar(bars, 5, &result)
		== PciResourceStatus::MissingResource);

	bars[5].flags = PCI_BAR_IO;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::NotMemory);
	bars[5].flags = PCI_BAR_MEMORY;
	bars[5].base = 0;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::MissingResource);
	bars[5].base = 0x90000000ULL;
	bars[5].size = 2;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::MissingResource);
	bars[5].size = 0x1001;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::InvalidAlignment);
	bars[5].size = 0x1000;
	bars[5].base = UINT64_MAX - 0x7fe;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::InvalidAlignment);
	bars[5].base = UINT64_MAX - 0xfff;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::AddressOverflow);
	bars[5].base = 0x90000000ULL;
	bars[5].flags = PCI_BAR_MEMORY | PCI_BAR_64BIT;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::InvalidBarWidth);
	bars[5].flags = PCI_BAR_MEMORY;
	bars[4].flags = PCI_BAR_MEMORY | PCI_BAR_64BIT;
	assert(GetDcn401RegisterBar(bars, 6, &result)
		== PciResourceStatus::InvalidBarWidth);

	return 0;
}
