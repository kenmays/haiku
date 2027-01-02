/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku kernel mapping and synchronization adapter for DCN401 MMIO.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_MMIO_PLATFORM_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_MMIO_PLATFORM_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "pci_resources.h"
#include "dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

status_t MapDcn401RegisterBar(const Dcn401RegisterBar& registerBar,
	area_id* mappedArea, volatile uint8_t** mmioBase);
status_t UnmapDcn401RegisterBar(area_id mappedArea);

status_t MapDcn401VbiosRom(uint64_t physicalBase, size_t romSize,
	area_id* mappedArea, const uint8_t** romBytes);
status_t UnmapDcn401VbiosRom(area_id mappedArea);

class HaikuDcn401AuxMmioPlatformOps : public Dcn401AuxMmioPlatformOps {
public:
	HaikuDcn401AuxMmioPlatformOps();
	~HaikuDcn401AuxMmioPlatformOps();

	bool Lock();
	void Unlock();
	void DelayMicroseconds(uint32_t delay);
	bool IsValid() const;

private:
	sem_id fLock;
};

} // namespace amdgpu_rdna4

#endif
