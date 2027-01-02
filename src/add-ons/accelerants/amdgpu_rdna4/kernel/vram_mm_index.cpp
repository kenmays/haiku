#include "vram_mm_index.h"

#include <string.h>

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kMmIndex = 0;
static const uint32_t kMmIndexHi = 6;
static const uint32_t kMmData = 1;
static const uint64_t kVramIndexAddressLimit = 1ULL << 63;
static const uint32_t kMmIndexEnable = 0x80000000;

class ScopedVramLock {
public:
	explicit ScopedVramLock(VramIndexRegisterIo& io)
		:
		fIo(io)
	{
	}

	~ScopedVramLock()
	{
		fIo.Unlock();
	}

private:
	VramIndexRegisterIo& fIo;
};

} // anonymous namespace


VramMmIndexStatus
ReadVramViaMmIndex(VramIndexRegisterIo& io, uint64_t offset,
	void* destination, size_t size)
{
	if (destination == nullptr || size == 0)
		return VramMmIndexStatus::InvalidArgument;
	if ((offset & 3) != 0 || (size & 3) != 0)
		return VramReadStatus::UnalignedRange;
	if ((uint64_t)size > UINT64_MAX - offset
		|| offset + (uint64_t)size > kVramIndexAddressLimit) {
		return VramReadStatus::AddressOverflow;
	}
	if (!io.Lock())
		return VramReadStatus::LockFailed;
	ScopedVramLock unlock(io);

	uint8_t* output = (uint8_t*)destination;
	uint32_t previousHigh = UINT32_MAX;
	const uint64_t end = offset + size;
	for (uint64_t position = offset; position < end; position += 4) {
		const uint32_t high = (uint32_t)(position >> 31);
		const uint32_t index = (uint32_t)position | kMmIndexEnable;
		if (!io.WriteRegister(kMmIndex, index))
			return VramReadStatus::RegisterAccessFailed;
		if (high != previousHigh) {
			if (!io.WriteRegister(kMmIndexHi, high))
				return VramReadStatus::RegisterAccessFailed;
			previousHigh = high;
		}

		uint32_t value = 0;
		if (!io.ReadRegister(kMmData, &value))
			return VramReadStatus::RegisterAccessFailed;
		memcpy(output, &value, sizeof(value));
		output += sizeof(value);
	}
	return VramReadStatus::Ok;
}


VramMmIndexStatus
WriteVramViaMmIndex(VramIndexRegisterIo& io, uint64_t offset,
	const void* source, size_t size)
{
	if (source == nullptr || size == 0)
		return VramMmIndexStatus::InvalidArgument;
	if ((offset & 3) != 0 || (size & 3) != 0)
		return VramMmIndexStatus::UnalignedRange;
	if ((uint64_t)size > UINT64_MAX - offset
		|| offset + (uint64_t)size > kVramIndexAddressLimit) {
		return VramMmIndexStatus::AddressOverflow;
	}
	if (!io.Lock())
		return VramMmIndexStatus::LockFailed;
	ScopedVramLock unlock(io);

	const uint8_t* input = (const uint8_t*)source;
	uint32_t previousHigh = UINT32_MAX;
	const uint64_t end = offset + size;
	for (uint64_t position = offset; position < end; position += 4) {
		const uint32_t high = (uint32_t)(position >> 31);
		const uint32_t index = (uint32_t)position | kMmIndexEnable;
		if (!io.WriteRegister(kMmIndex, index))
			return VramMmIndexStatus::RegisterAccessFailed;
		if (high != previousHigh) {
			if (!io.WriteRegister(kMmIndexHi, high))
				return VramMmIndexStatus::RegisterAccessFailed;
			previousHigh = high;
		}

		uint32_t value = 0;
		memcpy(&value, input, sizeof(value));
		if (!io.WriteRegister(kMmData, value))
			return VramMmIndexStatus::RegisterAccessFailed;
		input += sizeof(value);
	}
	return VramMmIndexStatus::Ok;
}


} // namespace amdgpu_rdna4
