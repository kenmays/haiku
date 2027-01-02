/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Haiku BAR5 MM_INDEX/MM_DATA register adapter.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_INDEX_IO_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_VRAM_INDEX_IO_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "vram_mm_index.h"

namespace amdgpu_rdna4 {

class HaikuVramIndexRegisterIo : public VramIndexRegisterIo {
public:
	HaikuVramIndexRegisterIo(volatile uint8_t* mmioBase, size_t mmioSize);
	~HaikuVramIndexRegisterIo();

	bool Lock();
	void Unlock();
	bool ReadRegister(uint32_t index, uint32_t* value);
	bool WriteRegister(uint32_t index, uint32_t value);
	bool IsValid() const;

private:
	sem_id fLock;
	volatile uint8_t* fMmioBase;
	size_t fMmioSize;
};

} // namespace amdgpu_rdna4

#endif
