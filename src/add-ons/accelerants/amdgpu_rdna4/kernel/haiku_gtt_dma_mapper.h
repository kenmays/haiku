/*
 * Copyright 2027 Haiku RDNA4 driver contributors.
 * Distributed under the terms of the MIT license.
 */
#ifndef AMDGPU_RDNA4_HAIKU_GTT_DMA_MAPPER_H
#define AMDGPU_RDNA4_HAIKU_GTT_DMA_MAPPER_H

#include <KernelExport.h>
#include <PCI.h>
#include <SupportDefs.h>

#include "gtt_dma_mapping.h"

namespace amd::rdna4 {

// Pins a page-aligned kernel buffer and exposes the PCI-translated DMA
// segments until Unmap() succeeds. All scratch/output arrays are caller-owned.
// The caller must stop GPU access before Unmap() and keep this object alive
// when an unlock failure requires a retry.
class HaikuGttDmaMapping {
public:
	HaikuGttDmaMapping();
	~HaikuGttDmaMapping();

	status_t Map(pci_module_info* pci, void* buffer, size_t size,
		bool deviceWritesToBuffer, physical_entry* physicalEntries,
		uint32 physicalEntryCapacity, GttPhysicalSegment* physicalSegments,
		size_t physicalSegmentCapacity, GttDmaSegment* dmaSegments,
		size_t dmaSegmentCapacity, size_t* dmaSegmentCount,
		uint8_t dmaAddressBits = 44);
	status_t Unmap();

	bool IsMapped() const { return fLocked; }

private:
	HaikuGttDmaMapping(const HaikuGttDmaMapping&);
	HaikuGttDmaMapping& operator=(const HaikuGttDmaMapping&);

	pci_module_info* fPci;
	void* fBuffer;
	size_t fSize;
	uint32 fLockFlags;
	bool fLocked;
};

} // namespace amd::rdna4

#endif
