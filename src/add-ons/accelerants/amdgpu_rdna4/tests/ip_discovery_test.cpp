#include "../kernel/ip_discovery.h"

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
RefreshBinaryChecksum(uint8_t* binary)
{
	Put16(binary + 8, Checksum(binary + 10, 502));
}

static void
RefreshTableAndBinaryChecksum(uint8_t* binary)
{
	Put16(binary + 14, Checksum(binary + 128, 160));
	RefreshBinaryChecksum(binary);
}

static size_t
MakeBinary(uint8_t* binary, bool use64Bit, uint16_t binaryMajor = 1)
{
	memset(binary, 0, 512);
	Put32(binary, kIpDiscoveryBinarySignature);
	Put16(binary + 4, binaryMajor);
	Put16(binary + 6, 0);
	Put16(binary + 10, 512);
	const size_t tableInfoOffset = binaryMajor == 2 ? 16 : 12;
	if (binaryMajor == 2) {
		Put16(binary + 12, 8); // Number of table entries.
		Put16(binary + 14, 0); // Padding.
	}
	Put16(binary + tableInfoOffset, 128); // IP discovery table offset.
	Put16(binary + tableInfoOffset + 2, 0); // Table checksum.
	Put16(binary + tableInfoOffset + 4, 160); // Table size.
	Put16(binary + tableInfoOffset + 6, 0); // IP_DISCOVERY table ID.

	uint8_t* table = binary + 128;
	Put32(table, kIpDiscoveryTableSignature);
	Put16(table + 4, 4);
	Put16(table + 6, 160);
	Put32(table + 8, 0);
	Put16(table + 12, 1); // One die.
	table[78] = use64Bit ? 1 : 0;
	Put16(table + 14, 0); // Die 0.
	Put16(table + 16, 208); // Absolute die offset.

	uint8_t* die = binary + 208;
	Put16(die, 0);
	Put16(die + 2, 1);
	uint8_t* ip = die + 4;
	Put16(ip, 271);
	ip[2] = 0;
	ip[3] = 2;
	ip[4] = 4;
	ip[5] = 0;
	ip[6] = 1;
	ip[7] = 0x21; // variant 2, sub-revision 1.
	if (use64Bit) {
		const uint64_t first = 0x123456789abcdef0ULL;
		const uint64_t second = 0x0fedcba987654321ULL;
		for (int i = 0; i < 8; ++i) {
			ip[8 + i] = (uint8_t)(first >> (i * 8));
			ip[16 + i] = (uint8_t)(second >> (i * 8));
		}
	} else {
		Put32(ip + 8, 0x12345678);
		Put32(ip + 12, 0x9abcdef0);
	}
	const size_t tableChecksum = Checksum(table, 160);
	Put16(binary + tableInfoOffset + 2, (uint16_t)tableChecksum);
	Put16(binary + 8, Checksum(binary + 10, 502));
	return 512;
}

int
main()
{
	uint8_t binary[512];
	IpDiscoveryInfo info = {};
	size_t size = MakeBinary(binary, false);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);
	assert(info.binaryVersionMajor == 1 && info.tableVersion == 4);
	assert(info.dieCount == 1 && info.ipCount == 1);
	assert(!info.baseAddresses64Bit);
	assert(info.ips[0].hardwareId == 271);
	assert(info.ips[0].major == 4 && info.ips[0].revision == 1);
	assert(info.ips[0].variant == 2 && info.ips[0].subRevision == 1);
	assert(info.ips[0].baseAddressCount == 2);
	assert(info.ips[0].baseAddresses[0] == 0x12345678);
	assert(info.ips[0].baseAddresses[1] == 0x9abcdef0);
	DiscoveredIp displayIp = {};
	assert(FindDcn401DisplayIp(info, 0, 0, &displayIp));
	assert(displayIp.hardwareId == kDcn401DisplayHardwareId);
	assert(displayIp.baseAddresses[0] == 0x12345678);
	assert(!FindDcn401DisplayIp(info, 0, 1, &displayIp));
	uint32_t registerOffsets[2] = {};
	size_t registerOffsetCount = 0;
	assert(BuildDcn401RegisterOffsets(info, 0, 0, registerOffsets, 2,
		&registerOffsetCount) == RegisterOffsetStatus::Ok);
	assert(registerOffsetCount == 2);
	assert(registerOffsets[0] == 0x12345678);
	assert(registerOffsets[1] == 0x9abcdef0);
	assert(BuildDcn401RegisterOffsets(info, 0, 0, registerOffsets, 1,
		&registerOffsetCount) == RegisterOffsetStatus::BufferTooSmall);

	size = MakeBinary(binary, true);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);
	assert(info.baseAddresses64Bit);
	assert(info.ips[0].baseAddresses[0] == 0x123456789abcdef0ULL);
	assert(info.ips[0].baseAddresses[1] == 0x0fedcba987654321ULL);
	assert(BuildDcn401RegisterOffsets(info, 0, 0, registerOffsets, 2,
		&registerOffsetCount) == RegisterOffsetStatus::Ok);
	assert(registerOffsets[0] == (0x9abcdef0U & 0x3fffffffU));
	assert(registerOffsets[1] == (0x87654321U & 0x3fffffffU));

	// MP0 register-base resolution mirrors Linux's MP0_HWID mapping
	// and the 64-bit base-address normalization used for reg_offset[].
	IpDiscoveryInfo mp0Info = {};
	mp0Info.ipCount = 1;
	mp0Info.ips[0].hardwareId = kMp0HardwareId;
	mp0Info.ips[0].dieId = 0;
	mp0Info.ips[0].instance = 0;
	mp0Info.ips[0].baseAddressCount = 1;
	mp0Info.ips[0].baseAddresses[0] = 0x00123000;
	uint32_t mp0Base = 0xdeadbeef;
	assert(BuildMp0RegisterBaseOffset(mp0Info, 0, 0, &mp0Base)
		== Mp0RegisterBaseStatus::Ok);
	assert(mp0Base == 0x00123000);
	mp0Info.baseAddresses64Bit = true;
	mp0Info.ips[0].baseAddresses[0] = 0x12345678abcdef01ULL;
	assert(BuildMp0RegisterBaseOffset(mp0Info, 0, 0, &mp0Base)
		== Mp0RegisterBaseStatus::Ok);
	assert(mp0Base == (0xabcdef01U & 0x3fffffffU));
	mp0Info.ips[0].baseAddressCount = 0;
	mp0Base = 0xdeadbeef;
	assert(BuildMp0RegisterBaseOffset(mp0Info, 0, 0, &mp0Base)
		== Mp0RegisterBaseStatus::NoBaseAddresses);
	assert(mp0Base == 0xdeadbeef);
	mp0Info.ips[0].baseAddressCount = 1;
	assert(BuildMp0RegisterBaseOffset(mp0Info, 0, 1, &mp0Base)
		== Mp0RegisterBaseStatus::Mp0IpNotFound);
	assert(BuildMp0RegisterBaseOffset(mp0Info, 0, 0, nullptr)
		== Mp0RegisterBaseStatus::InvalidArgument);

	// Version 2 uses a counted table list and a table ID in table_info.
	size = MakeBinary(binary, false, 2);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);
	assert(info.binaryVersionMajor == 2 && info.tableVersion == 4);

	// Die IDs are matched against the die_info record, not assumed to equal
	// the die's ordinal in the table.
	size = MakeBinary(binary, false);
	Put16(binary + 128 + 14, 3);
	Put16(binary + 208, 3);
	RefreshTableAndBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);
	assert(FindDcn401DisplayIp(info, 3, 0, &displayIp));

	// Reject a mismatched die header ID.
	size = MakeBinary(binary, false);
	Put16(binary + 208, 1);
	RefreshTableAndBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info)
		== IpDiscoveryStatus::InvalidDieId);

	// The inner header ID is retained as an opaque field by Linux and
	// must not be treated as the binary table-list ID.
	size = MakeBinary(binary, false);
	Put32(binary + 128 + 8, 0x12345678);
	RefreshTableAndBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);

	// Some firmware leaves table_info.size unset; the inner table size is
	// authoritative and must still be validated.
	size = MakeBinary(binary, false);
	Put16(binary + 16, 0);
	RefreshBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info) == IpDiscoveryStatus::Ok);

	assert(ParseIpDiscoveryV4(nullptr, size, &info)
		== IpDiscoveryStatus::InvalidArgument);
	assert(ParseIpDiscoveryV4(binary, size, nullptr)
		== IpDiscoveryStatus::InvalidArgument);
	assert(ParseIpDiscoveryV4(binary, 4, &info)
		== IpDiscoveryStatus::TruncatedBinary);

	binary[0] ^= 1;
	assert(ParseIpDiscoveryV4(binary, size, &info)
		== IpDiscoveryStatus::BadBinarySignature);
	size = MakeBinary(binary, false);
	binary[100] ^= 1;
	assert(ParseIpDiscoveryV4(binary, size, &info)
		== IpDiscoveryStatus::BadBinaryChecksum);
	size = MakeBinary(binary, false);
	binary[128] ^= 1;
	RefreshBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info)
		== IpDiscoveryStatus::BadTableSignature);
	size = MakeBinary(binary, false);
	binary[210] = 0xff;
	RefreshBinaryChecksum(binary);
	assert(ParseIpDiscoveryV4(binary, size, &info)
		== IpDiscoveryStatus::BadTableChecksum);


	// MMHUB 4.2.0's FB_LOCATION registers use the third discovered
	// base-address slot (BASE_IDX 2).
	IpDiscoveryInfo mmhubInfo = {};
	mmhubInfo.ipCount = 1;
	mmhubInfo.ips[0].hardwareId = kMmhubHardwareId;
	mmhubInfo.ips[0].dieId = 0;
	mmhubInfo.ips[0].instance = 0;
	mmhubInfo.ips[0].baseAddressCount = 3;
	mmhubInfo.ips[0].baseAddresses[2] = 0x00123000;
	uint32_t mmhubBase = 0xdeadbeef;
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 0, &mmhubBase)
		== MmhubRegisterBaseStatus::Ok);
	assert(mmhubBase == 0x00123000);
	mmhubInfo.baseAddresses64Bit = true;
	mmhubInfo.ips[0].baseAddresses[2] = 0x12345678abcdef01ULL;
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 0, &mmhubBase)
		== MmhubRegisterBaseStatus::Ok);
	assert(mmhubBase == (0xabcdef01U & 0x3fffffffU));
	mmhubInfo.ips[0].baseAddressCount = 2;
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 0, &mmhubBase)
		== MmhubRegisterBaseStatus::InsufficientBaseAddresses);
	mmhubInfo.ips[0].baseAddressCount = 3;
	mmhubInfo.ips[0].baseAddresses[2] = 0xffffff00U;
	mmhubInfo.baseAddresses64Bit = false;
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 0, &mmhubBase)
		== MmhubRegisterBaseStatus::InvalidBaseAddress);
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 1, &mmhubBase)
		== MmhubRegisterBaseStatus::MmhubIpNotFound);
	assert(BuildMmhubRegisterBaseOffset(mmhubInfo, 0, 0, nullptr)
		== MmhubRegisterBaseStatus::InvalidArgument);

	return 0;
}
