#include "../kernel/pci_ids.h"

#include <assert.h>

using namespace amdgpu_rdna4;

int
main()
{
	assert(kAmdPciVendorId == 0x1002);
	assert(Rdna4PciIdCount() == 3);

	const Rdna4PciId* navi48 = FindRdna4PciId(0x1002, 0x7550);
	assert(navi48 != nullptr);
	assert(navi48->asic == Rdna4PciAsic::Navi48);
	assert((navi48->flags & RDNA4_PCI_DISPLAY_CANDIDATE) != 0);
	assert((navi48->flags & RDNA4_PCI_PROBE_ONLY) == 0);
	assert(IsRdna4DisplayQualified(navi48));

	const Rdna4PciId* aiPro = FindRdna4PciId(0x1002, 0x7551);
	assert(aiPro != nullptr);
	assert(aiPro->asic == Rdna4PciAsic::Navi48);
	assert(aiPro->flags == RDNA4_PCI_PROBE_ONLY);
	assert(!IsRdna4DisplayQualified(aiPro));

	const Rdna4PciId* navi44 = FindRdna4PciId(0x1002, 0x7590);
	assert(navi44 != nullptr);
	assert(navi44->asic == Rdna4PciAsic::Navi44);
	assert(navi44->flags == RDNA4_PCI_PROBE_ONLY);
	assert(!IsRdna4DisplayQualified(navi44));

	assert(FindRdna4PciId(0x1002, 0x7552) == nullptr);
	assert(!IsRdna4DisplayQualified(nullptr));
	assert(FindRdna4PciId(0x1022, 0x7550) == nullptr);
	assert(Rdna4PciIdAt(3) == nullptr);
	assert(Rdna4PciIdAt(0) == navi48);
	return 0;
}
