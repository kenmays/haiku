/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable AMD MM_INDEX/MM_DATA VRAM read path.
 */
#ifndef HAIKU_AMDGPU_RDNA4_VRAM_MM_INDEX_H
#define HAIKU_AMDGPU_RDNA4_VRAM_MM_INDEX_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

class VramIndexRegisterIo {
public:
	virtual ~VramIndexRegisterIo() {}
	virtual bool Lock() = 0;
	virtual void Unlock() = 0;
	virtual bool ReadRegister(uint32_t index, uint32_t* value) = 0;
	virtual bool WriteRegister(uint32_t index, uint32_t value) = 0;
};

enum class VramMmIndexStatus : uint8_t {
	Ok,
	InvalidArgument,
	UnalignedRange,
	AddressOverflow,
	LockFailed,
	RegisterAccessFailed
};

using VramReadStatus = VramMmIndexStatus;
using VramWriteStatus = VramMmIndexStatus;

VramMmIndexStatus ReadVramViaMmIndex(VramIndexRegisterIo& io,
	uint64_t offset, void* destination, size_t size);
VramMmIndexStatus WriteVramViaMmIndex(VramIndexRegisterIo& io,
	uint64_t offset, const void* source, size_t size);

} // namespace amdgpu_rdna4

#endif
