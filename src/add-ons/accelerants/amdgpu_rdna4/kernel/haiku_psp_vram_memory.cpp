/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */
#include "haiku_psp_vram_memory.h"

#include <KernelExport.h>

#include <cstdlib>
#include <cstring>
#include <limits>

namespace amdgpu_rdna4 {

struct HaikuPspVramMemoryProvider::Allocation {
	HaikuPspVramMemoryProvider* owner;
	uint64_t vramOffset;
	uint64_t size;
	uint8_t* cpuShadow;
};


HaikuPspVramMemoryProvider::HaikuPspVramMemoryProvider(
	HaikuDcn401VramAccess& vramAccess, uint64_t vramMcBase)
	:
	fVramAccess(vramAccess),
	fVramMcBase(vramMcBase),
	fOutstandingAllocations(0),
	fLock(create_sem(1, "amdgpu_rdna4 PSP VRAM provider"))
{
}


HaikuPspVramMemoryProvider::~HaikuPspVramMemoryProvider()
{
	if (atomic_get(&fOutstandingAllocations) != 0)
		panic("amdgpu_rdna4: destroying PSP VRAM provider with live allocations");
	if (fLock >= B_OK) {
		status_t status = delete_sem(fLock);
		if (status != B_OK)
			panic("amdgpu_rdna4: failed to delete PSP VRAM provider lock");
	}
}


bool
HaikuPspVramMemoryProvider::IsValid() const
{
	const uint64_t totalSize = fVramAccess.IsValid()
		? fVramAccess.TotalSize() : 0;
	return fLock >= B_OK && totalSize != 0
		&& totalSize <= std::numeric_limits<uint64_t>::max() - fVramMcBase;
}


int32
HaikuPspVramMemoryProvider::OutstandingAllocations()
{
	return atomic_get(&fOutstandingAllocations);
}


amd::rdna4::PspV14MemoryProvider
HaikuPspVramMemoryProvider::GetProvider()
{
	return {this, Allocate, Release, SyncForDevice, SyncForCpu};
}


bool
HaikuPspVramMemoryProvider::Allocate(void* context, uint64_t size,
	uint64_t alignment, uint32_t allowedDomains,
	amd::rdna4::PspV14MemoryAllocation* allocation)
{
	auto* provider = static_cast<HaikuPspVramMemoryProvider*>(context);
	if (provider == nullptr || allocation == nullptr || !provider->IsValid()
		|| size == 0 || static_cast<uint64_t>(static_cast<size_t>(size)) != size
		|| alignment == 0 || (alignment & (alignment - 1)) != 0
		|| (allowedDomains & amd::rdna4::kPspV14MemoryDomainVram) == 0
		|| (allowedDomains & ~amd::rdna4::kPspV14MemoryDomainMask) != 0) {
		return false;
	}

	if (acquire_sem(provider->fLock) != B_OK)
		return false;

	uint64_t vramOffset = 0;
	if (provider->fVramAccess.Allocate(size, alignment, &vramOffset) != B_OK) {
		release_sem(provider->fLock);
		return false;
	}

	if (vramOffset > std::numeric_limits<uint64_t>::max()
			- provider->fVramMcBase) {
		provider->fVramAccess.Free(vramOffset, size);
		release_sem(provider->fLock);
		return false;
	}
	const uint64_t mcAddress = provider->fVramMcBase + vramOffset;
	if ((mcAddress & (alignment - 1)) != 0) {
		provider->fVramAccess.Free(vramOffset, size);
		release_sem(provider->fLock);
		return false;
	}

	uint8_t* cpuShadow = static_cast<uint8_t*>(std::malloc(
		static_cast<size_t>(size)));
	if (cpuShadow == nullptr) {
		provider->fVramAccess.Free(vramOffset, size);
		release_sem(provider->fLock);
		return false;
	}
	std::memset(cpuShadow, 0, static_cast<size_t>(size));

	auto* handle = static_cast<Allocation*>(std::malloc(sizeof(Allocation)));
	if (handle == nullptr) {
		std::free(cpuShadow);
		provider->fVramAccess.Free(vramOffset, size);
		release_sem(provider->fLock);
		return false;
	}
	handle->owner = provider;
	handle->vramOffset = vramOffset;
	handle->size = size;
	handle->cpuShadow = cpuShadow;

	allocation->cpuAddress = cpuShadow;
	allocation->mcAddress = mcAddress;
	allocation->size = size;
	allocation->handle = handle;
	allocation->domain = amd::rdna4::PspV14MemoryDomain::Vram;
	atomic_add(&provider->fOutstandingAllocations, 1);
	release_sem(provider->fLock);
	return true;
}


bool
HaikuPspVramMemoryProvider::Release(void* context,
	amd::rdna4::PspV14MemoryAllocation* allocation)
{
	auto* provider = static_cast<HaikuPspVramMemoryProvider*>(context);
	if (provider == nullptr || allocation == nullptr
		|| allocation->handle == nullptr) {
		return false;
	}
	if (acquire_sem(provider->fLock) != B_OK)
		return false;
	auto* handle = static_cast<Allocation*>(allocation->handle);
	if (handle->owner != provider || handle->cpuShadow == nullptr
		|| allocation->cpuAddress != handle->cpuShadow
		|| allocation->size != handle->size
		|| allocation->domain != amd::rdna4::PspV14MemoryDomain::Vram
		|| handle->vramOffset > std::numeric_limits<uint64_t>::max()
			- provider->fVramMcBase
		|| allocation->mcAddress != provider->fVramMcBase
			+ handle->vramOffset) {
		release_sem(provider->fLock);
		return false;
	}

	// The provider lock excludes concurrent sync callbacks. The VRAM allocator
	// independently refuses to free a range that is still pinned by MM_INDEX IO.
	if (provider->fVramAccess.Free(handle->vramOffset, handle->size) != B_OK) {
		release_sem(provider->fLock);
		return false;
	}
	std::free(handle->cpuShadow);
	std::free(handle);
	atomic_add(&provider->fOutstandingAllocations, -1);
	*allocation = {};
	release_sem(provider->fLock);
	return true;
}


bool
HaikuPspVramMemoryProvider::SyncForDevice(void* context,
	const amd::rdna4::PspV14MemoryAllocation* allocation,
	uint64_t offset, uint64_t size)
{
	auto* provider = static_cast<HaikuPspVramMemoryProvider*>(context);
	if (provider == nullptr || allocation == nullptr
		|| allocation->handle == nullptr || size == 0) {
		return false;
	}
	if (acquire_sem(provider->fLock) != B_OK)
		return false;
	auto* handle = static_cast<Allocation*>(allocation->handle);
	if (handle->owner != provider || handle->cpuShadow == nullptr
		|| allocation->cpuAddress != handle->cpuShadow
		|| allocation->size != handle->size
		|| allocation->domain != amd::rdna4::PspV14MemoryDomain::Vram
		|| handle->vramOffset > std::numeric_limits<uint64_t>::max()
			- provider->fVramMcBase
		|| allocation->mcAddress != provider->fVramMcBase
			+ handle->vramOffset
		|| offset > handle->size || size > handle->size - offset
		|| offset > std::numeric_limits<uint64_t>::max() - handle->vramOffset
		|| size > std::numeric_limits<size_t>::max()) {
		release_sem(provider->fLock);
		return false;
	}
	status_t status = provider->fVramAccess.Write(
		handle->vramOffset + offset, handle->cpuShadow + offset,
		static_cast<size_t>(size));
	if (status != B_OK) {
		release_sem(provider->fLock);
		return false;
	}
	// Order MM_INDEX data writes before the subsequent PSP ring-pointer write.
	memory_write_barrier();
	release_sem(provider->fLock);
	return true;
}


bool
HaikuPspVramMemoryProvider::SyncForCpu(void* context,
	const amd::rdna4::PspV14MemoryAllocation* allocation,
	uint64_t offset, uint64_t size)
{
	auto* provider = static_cast<HaikuPspVramMemoryProvider*>(context);
	if (provider == nullptr || allocation == nullptr
		|| allocation->handle == nullptr || size == 0) {
		return false;
	}
	if (acquire_sem(provider->fLock) != B_OK)
		return false;
	auto* handle = static_cast<Allocation*>(allocation->handle);
	if (handle->owner != provider || handle->cpuShadow == nullptr
		|| allocation->cpuAddress != handle->cpuShadow
		|| allocation->size != handle->size
		|| allocation->domain != amd::rdna4::PspV14MemoryDomain::Vram
		|| handle->vramOffset > std::numeric_limits<uint64_t>::max()
			- provider->fVramMcBase
		|| allocation->mcAddress != provider->fVramMcBase
			+ handle->vramOffset
		|| offset > handle->size || size > handle->size - offset
		|| offset > std::numeric_limits<uint64_t>::max() - handle->vramOffset
		|| size > std::numeric_limits<size_t>::max()) {
		release_sem(provider->fLock);
		return false;
	}
	if (provider->fVramAccess.Read(handle->vramOffset + offset,
			handle->cpuShadow + offset, static_cast<size_t>(size)) != B_OK) {
		release_sem(provider->fLock);
		return false;
	}
	// Make the MM_INDEX readback visible before the caller parses the shadow.
	memory_read_barrier();
	release_sem(provider->fLock);
	return true;
}

} // namespace amdgpu_rdna4
