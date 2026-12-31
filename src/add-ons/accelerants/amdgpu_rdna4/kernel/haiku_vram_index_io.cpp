#include "haiku_vram_index_io.h"

namespace amdgpu_rdna4 {

HaikuVramIndexRegisterIo::HaikuVramIndexRegisterIo(
	volatile uint8_t* mmioBase, size_t mmioSize)
	:
	fLock(create_sem(1, "amdgpu_rdna4 MM_INDEX")),
	fMmioBase(mmioBase),
	fMmioSize(mmioSize)
{
}


HaikuVramIndexRegisterIo::~HaikuVramIndexRegisterIo()
{
	if (fLock >= B_OK)
		delete_sem(fLock);
}


bool
HaikuVramIndexRegisterIo::Lock()
{
	return fLock >= B_OK && acquire_sem(fLock) == B_OK;
}


void
HaikuVramIndexRegisterIo::Unlock()
{
	if (fLock >= B_OK)
		release_sem(fLock);
}


bool
HaikuVramIndexRegisterIo::ReadRegister(uint32_t index, uint32_t* value)
{
	if (fMmioBase == nullptr || value == nullptr)
		return false;
	const uint64_t byteOffset = (uint64_t)index * sizeof(uint32_t);
	if (byteOffset > fMmioSize
		|| sizeof(uint32_t) > fMmioSize - byteOffset) {
		return false;
	}
	__sync_synchronize();
	*value = *(volatile uint32_t*)(fMmioBase + byteOffset);
	__sync_synchronize();
	return true;
}


bool
HaikuVramIndexRegisterIo::WriteRegister(uint32_t index, uint32_t value)
{
	if (fMmioBase == nullptr)
		return false;
	const uint64_t byteOffset = (uint64_t)index * sizeof(uint32_t);
	if (byteOffset > fMmioSize
		|| sizeof(uint32_t) > fMmioSize - byteOffset) {
		return false;
	}
	__sync_synchronize();
	*(volatile uint32_t*)(fMmioBase + byteOffset) = value;
	__sync_synchronize();
	return true;
}


bool
HaikuVramIndexRegisterIo::IsValid() const
{
	return fLock >= B_OK && fMmioBase != nullptr;
}

} // namespace amdgpu_rdna4
