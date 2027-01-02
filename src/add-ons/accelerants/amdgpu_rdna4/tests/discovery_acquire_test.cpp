#include "../kernel/discovery_acquire.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

static void
Put16(uint8_t* p, uint16_t value)
{
	p[0] = (uint8_t)value;
	p[1] = (uint8_t)(value >> 8);
}

static void
Put32(uint8_t* p, uint32_t value)
{
	p[0] = (uint8_t)value;
	p[1] = (uint8_t)(value >> 8);
	p[2] = (uint8_t)(value >> 16);
	p[3] = (uint8_t)(value >> 24);
}

static uint16_t
Checksum(const uint8_t* p, size_t size)
{
	uint16_t sum = 0;
	for (size_t i = 0; i < size; ++i)
		sum = (uint16_t)(sum + p[i]);
	return sum;
}

static void
MakeDiscoveryBinary(uint8_t* binary, size_t size)
{
	memset(binary, 0, size);
	Put32(binary, kIpDiscoveryBinarySignature);
	Put16(binary + 4, 1);
	Put16(binary + 10, 512);
	Put16(binary + 12, 128);
	Put16(binary + 16, 160);

	uint8_t* table = binary + 128;
	Put32(table, kIpDiscoveryTableSignature);
	Put16(table + 4, 4);
	Put16(table + 6, 160);
	Put16(table + 12, 1);
	Put16(table + 14, 0);
	Put16(table + 16, 208);

	uint8_t* die = binary + 208;
	Put16(die, 0);
	Put16(die + 2, 1);
	uint8_t* ip = die + 4;
	Put16(ip, kDcn401DisplayHardwareId);
	ip[2] = 0;
	ip[3] = 1;
	ip[4] = 4;
	ip[5] = 0;
	ip[6] = 1;
	ip[7] = 0;
	Put32(ip + 8, 0x12345678);

	Put16(binary + 14, Checksum(table, 160));
	Put16(binary + 8, Checksum(binary + 10, 502));
}

class FakeDiscoveryTmrReader : public DiscoveryTmrReader {
public:
	FakeDiscoveryTmrReader()
		:
		fReserveOk(true),
		fReadOk(true),
		fMapOk(true),
		fUnmapOk(true),
		fReleaseOk(true),
		fSystemMemoryReserved(false),
		fReserved(false),
		fUnmaps(0),
		fLastOffset(0),
		fLastSize(0)
	{
		memset(fMemory, 0, sizeof(fMemory));
	}

	bool IsSystemMemoryRangeReserved(uint64_t, size_t) const override
	{
		return fSystemMemoryReserved;
	}

	bool ReserveTmr(const DiscoveryTmrLocation& location)
	{
		fLastOffset = location.offset;
		fLastSize = location.size;
		if (!fReserveOk)
			return false;
		fReserved = true;
		return true;
	}

	bool ReleaseTmr(const DiscoveryTmrLocation&)
	{
		if (!fReleaseOk)
			return false;
		fReserved = false;
		return true;
	}

	bool ReadVram(uint64_t offset, uint8_t* destination, size_t size)
	{
		fLastOffset = offset;
		fLastSize = (uint32_t)size;
		if (!fReadOk || size > sizeof(fMemory) || destination == nullptr)
			return false;
		memcpy(destination, fMemory, size);
		return true;
	}

	bool MapSystemMemory(uint64_t physicalAddress, size_t size,
		const uint8_t** address, void** cookie)
	{
		fLastOffset = physicalAddress;
		fLastSize = (uint32_t)size;
		if (!fMapOk || size > sizeof(fMemory))
			return false;
		*address = fMemory;
		*cookie = this;
		return true;
	}

	bool UnmapSystemMemory(void* cookie, const uint8_t* address, size_t)
	{
		assert(cookie == this && address == fMemory);
		++fUnmaps;
		if (!fUnmapOk)
			return false;
		return true;
	}

	bool fReserveOk;
	bool fReadOk;
	bool fMapOk;
	bool fUnmapOk;
	bool fReleaseOk;
	bool fSystemMemoryReserved;
	bool fReserved;
	uint32_t fUnmaps;
	uint64_t fLastOffset;
	uint32_t fLastSize;
	uint8_t fMemory[16 * 1024];
};

int
main()
{
	FakeDiscoveryTmrReader reader;
	MakeDiscoveryBinary(reader.fMemory, sizeof(reader.fMemory));
	uint8_t buffer[16 * 1024] = {};
	IpDiscoveryInfo info = {};
	AcquiredIpDiscovery acquired = {};

	DiscoveryTmrInputs inputs = {};
	inputs.vramSizeBytes = 8ULL * 1024 * 1024 * 1024;
	inputs.defaultVramSignatureValid = true;
	DiscoveryTmrLocation directLocation = {};
	assert(ResolveDiscoveryTmr(inputs, &directLocation)
		== DiscoveryTmrStatus::Ok);
	assert(directLocation.size == kDiscoveryTmrSize);
	assert(ParseIpDiscoveryV4(reader.fMemory, sizeof(reader.fMemory), &info)
		== IpDiscoveryStatus::Ok);
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::Ok);
	assert(info.ipCount == 1);
	assert(info.ips[0].hardwareId == kDcn401DisplayHardwareId);
	assert(reader.fReserved);
	assert(acquired.tmrReserved);
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::InvalidArgument);
	assert(reader.fReserved);
	assert(reader.fLastOffset == inputs.vramSizeBytes - kDiscoveryTmrOffset);
	reader.fReleaseOk = false;
	assert(!ReleaseAcquiredIpDiscovery(reader, &acquired));
	assert(reader.fReserved && acquired.tmrReserved);
	reader.fReleaseOk = true;
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));
	assert(!reader.fReserved && !acquired.tmrReserved);
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));

	// A read failure releases a TMR reservation before returning.
	reader.fReadOk = false;
	reader.fReleaseOk = false;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::TmrReleaseFailed);
	assert(reader.fReserved && acquired.tmrReserved);
	reader.fReleaseOk = true;
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));
	assert(!reader.fReserved && !acquired.tmrReserved);
	reader.fReadOk = true;

	reader.fReserveOk = false;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::ReserveFailed);
	reader.fReserveOk = true;

	assert(AcquireIpDiscovery(inputs, reader, buffer, 1,
		&info, &acquired) == DiscoveryAcquireStatus::BufferTooSmall);

	// PSP scratch-register TMR in system memory is independently
	// validated by the active reader; caller-supplied trust is ignored.
	inputs = {};
	inputs.scratchSize = sizeof(buffer);
	inputs.scratchOffsetLow = 0x20000000;
	inputs.scratchOffsetHigh = 1;
	inputs.scratchAddressSpace
		= DiscoveryTmrScratchAddressSpace::SystemMemory;
	inputs.systemMemoryTmrRangeReserved = true;
	reader.fSystemMemoryReserved = false;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::ResolveFailed);
	reader.fSystemMemoryReserved = true;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::Ok);
	assert(reader.fLastOffset == 0x120000000ULL);
	assert(reader.fLastSize == sizeof(buffer));
	assert(reader.fUnmaps == 1);
	assert(!acquired.tmrReserved);
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));

	// ACPI fallback maps system memory and always unmaps after copying.
	inputs = {};
	inputs.hasAcpiTmr = true;
	inputs.acpiTmrBase = 0x100000000ULL;
	inputs.acpiTmrSize = 2 * 1024 * 1024;
	reader.fSystemMemoryReserved = false;
	reader.fMapOk = true;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::ResolveFailed);
	inputs.systemMemoryTmrRangeReserved = true; // Must not override the reader.
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::ResolveFailed);
	reader.fSystemMemoryReserved = true;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::Ok);
	assert(reader.fUnmaps == 2);
	assert(!acquired.tmrReserved);
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));

	reader.fMapOk = false;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::MapFailed);
	reader.fMapOk = true;

	// A failed system-memory unmap retains its cookie for explicit retry.
	reader.fUnmapOk = false;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::SystemMemoryUnmapFailed);
	assert(acquired.systemMemoryMapped);
	reader.fUnmapOk = true;
	assert(ReleaseAcquiredIpDiscovery(reader, &acquired));
	assert(!acquired.systemMemoryMapped);

	// Invalid binary must not leak a reserved TMR.
	inputs = {};
	inputs.vramSizeBytes = 8ULL * 1024 * 1024 * 1024;
	inputs.defaultVramSignatureValid = true;
	reader.fMemory[0] ^= 1;
	assert(AcquireIpDiscovery(inputs, reader, buffer, sizeof(buffer),
		&info, &acquired) == DiscoveryAcquireStatus::ParseFailed);
	assert(!reader.fReserved);

	return 0;
}
