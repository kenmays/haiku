#include "pci_ids.h"

namespace amdgpu_rdna4 {

namespace {

// PCI IDs cross-checked against pciutils pci.ids. Flags are intentionally
// conservative: an ASIC ID does not establish connector routing, display IP
// compatibility, board firmware, or a tested Haiku display path.
static const Rdna4PciId kRdna4PciIds[] = {
	{kAmdPciVendorId, 0x7550, Rdna4PciAsic::Navi48,
		RDNA4_PCI_DISPLAY_CANDIDATE, "Navi 48 (Radeon RX 9070 family)"},
	{kAmdPciVendorId, 0x7551, Rdna4PciAsic::Navi48,
		RDNA4_PCI_PROBE_ONLY, "Navi 48 (Radeon AI PRO R9700)"},
	{kAmdPciVendorId, 0x7590, Rdna4PciAsic::Navi44,
		RDNA4_PCI_PROBE_ONLY, "Navi 44 (Radeon RX 9050/9060 XT family)"}
};

} // anonymous namespace


const Rdna4PciId*
FindRdna4PciId(uint16_t vendorId, uint16_t deviceId)
{
	for (size_t i = 0; i < sizeof(kRdna4PciIds) / sizeof(kRdna4PciIds[0]); ++i) {
		if (kRdna4PciIds[i].vendorId == vendorId
			&& kRdna4PciIds[i].deviceId == deviceId) {
			return &kRdna4PciIds[i];
		}
	}
	return nullptr;
}


const Rdna4PciId*
Rdna4PciIdAt(size_t index)
{
	if (index >= sizeof(kRdna4PciIds) / sizeof(kRdna4PciIds[0]))
		return nullptr;
	return &kRdna4PciIds[index];
}


size_t
Rdna4PciIdCount()
{
	return sizeof(kRdna4PciIds) / sizeof(kRdna4PciIds[0]);
}


bool
IsRdna4DisplayQualified(const Rdna4PciId* pciId)
{
	return pciId != nullptr
		&& pciId->asic == Rdna4PciAsic::Navi48
		&& (pciId->flags & RDNA4_PCI_DISPLAY_CANDIDATE) != 0
		&& (pciId->flags & RDNA4_PCI_PROBE_ONLY) == 0;
}

} // namespace amdgpu_rdna4
