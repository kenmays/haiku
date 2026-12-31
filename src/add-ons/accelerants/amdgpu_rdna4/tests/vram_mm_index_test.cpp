#include "../kernel/vram_mm_index.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeVramIndexIo : public VramIndexRegisterIo {
public:
	FakeVramIndexIo()
		:
		baseOffset(0),
		locked(false),
		lockOk(true),
		readOk(true),
		writeOk(true),
		unlockCount(0),
		lowIndex(0),
		highIndex(0),
		highWrites(0)
	{
		memset(memory, 0, sizeof(memory));
	}

	bool Lock()
	{
		if (!lockOk || locked)
			return false;
		locked = true;
		return true;
	}

	void Unlock()
	{
		assert(locked);
		locked = false;
		++unlockCount;
	}

	bool ReadRegister(uint32_t index, uint32_t* value)
	{
		if (!readOk || !locked || value == nullptr || index != 1)
			return false;
		const uint64_t address = ((uint64_t)highIndex << 31)
			| (lowIndex & 0x7fffffff);
		if (address < baseOffset || address - baseOffset > sizeof(memory) - 4)
			return false;
		memcpy(value, memory + (size_t)(address - baseOffset), 4);
		return true;
	}

	bool WriteRegister(uint32_t index, uint32_t value)
	{
		if (!writeOk || !locked)
			return false;
		if (index == 0) {
			lowIndex = value;
			return true;
		}
		if (index == 6) {
			highIndex = value;
			++highWrites;
			return true;
		}
		return false;
	}

	uint64_t baseOffset;
	bool locked;
	bool lockOk;
	bool readOk;
	bool writeOk;
	uint32_t unlockCount;
	uint32_t lowIndex;
	uint32_t highIndex;
	uint32_t highWrites;
	uint8_t memory[32];
};

int
main()
{
	FakeVramIndexIo io;
	for (uint32_t i = 0; i < sizeof(io.memory); ++i)
		io.memory[i] = (uint8_t)(i + 1);

	uint8_t output[16] = {};
	assert(ReadVramViaMmIndex(io, 0, output, sizeof(output))
		== VramReadStatus::Ok);
	assert(memcmp(output, io.memory, sizeof(output)) == 0);
	assert(!io.locked && io.unlockCount == 1);
	assert(io.highWrites == 1 && io.highIndex == 0);

	// A 64-bit VRAM offset is split across MM_INDEX and MM_INDEX_HI.
	io.baseOffset = 0x100100000ULL;
	io.highWrites = 0;
	memset(output, 0, sizeof(output));
	assert(ReadVramViaMmIndex(io, io.baseOffset, output, 8)
		== VramReadStatus::Ok);
	assert(memcmp(output, io.memory, 8) == 0);
	assert(io.highIndex == 2);
	assert(io.highWrites == 1);
	assert(!io.locked && io.unlockCount == 2);

	assert(ReadVramViaMmIndex(io, 1, output, 4)
		== VramReadStatus::UnalignedRange);
	assert(ReadVramViaMmIndex(io, 0, output, 3)
		== VramReadStatus::UnalignedRange);
	assert(ReadVramViaMmIndex(io, 0, output, 0)
		== VramReadStatus::InvalidArgument);
	assert(ReadVramViaMmIndex(io, 0, nullptr, 4)
		== VramReadStatus::InvalidArgument);
	assert(ReadVramViaMmIndex(io, 0x7ffffffffffffffcULL, output, 8)
		== VramReadStatus::AddressOverflow);

	io.lockOk = false;
	assert(ReadVramViaMmIndex(io, 0, output, 4)
		== VramReadStatus::LockFailed);
	io.lockOk = true;
	io.writeOk = false;
	assert(ReadVramViaMmIndex(io, 0, output, 4)
		== VramReadStatus::RegisterAccessFailed);
	assert(!io.locked);
	io.writeOk = true;
	io.readOk = false;
	assert(ReadVramViaMmIndex(io, 0, output, 4)
		== VramReadStatus::RegisterAccessFailed);
	assert(!io.locked);

	return 0;
}
