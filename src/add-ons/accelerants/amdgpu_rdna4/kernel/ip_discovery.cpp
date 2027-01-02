#include "ip_discovery.h"

#include <string.h>

namespace amdgpu_rdna4 {

namespace {

static uint16_t
ReadLe16(const uint8_t* data)
{
	return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t
ReadLe32(const uint8_t* data)
{
	return (uint32_t)data[0] | ((uint32_t)data[1] << 8)
		| ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static uint64_t
ReadLe64(const uint8_t* data)
{
	return (uint64_t)ReadLe32(data)
		| ((uint64_t)ReadLe32(data + 4) << 32);
}

static uint16_t
Checksum16(const uint8_t* data, size_t size)
{
	uint16_t sum = 0;
	for (size_t i = 0; i < size; ++i)
		sum = (uint16_t)(sum + data[i]);
	return sum;
}

static bool
RangeIsValid(size_t offset, size_t length, size_t limit)
{
	return offset <= limit && length <= limit - offset;
}

} // anonymous namespace


IpDiscoveryStatus
ParseIpDiscoveryV4(const uint8_t* binary, size_t binarySize,
	IpDiscoveryInfo* result)
{
	if (binary == nullptr || result == nullptr)
		return IpDiscoveryStatus::InvalidArgument;
	if (binarySize < 12)
		return IpDiscoveryStatus::TruncatedBinary;
	if (ReadLe32(binary) != kIpDiscoveryBinarySignature)
		return IpDiscoveryStatus::BadBinarySignature;

	const uint16_t binaryMajor = ReadLe16(binary + 4);
	const uint16_t binaryMinor = ReadLe16(binary + 6);
	if (binaryMajor > 2)
		return IpDiscoveryStatus::UnsupportedBinaryVersion;

	const uint16_t binaryChecksum = ReadLe16(binary + 8);
	const size_t declaredBinarySize = ReadLe16(binary + 10);
	if (declaredBinarySize < 12 || declaredBinarySize > binarySize)
		return IpDiscoveryStatus::InvalidBinarySize;
	if (Checksum16(binary + 10, declaredBinarySize - 10)
			!= binaryChecksum) {
		return IpDiscoveryStatus::BadBinaryChecksum;
	}

	size_t tableListOffset = 12;
	size_t tableCount = 8;
	if (binaryMajor == 2) {
		if (!RangeIsValid(12, 4, declaredBinarySize))
			return IpDiscoveryStatus::TruncatedBinary;
		tableCount = ReadLe16(binary + 12);
		tableListOffset = 16;
		if (tableCount == 0 || tableCount > 32)
			return IpDiscoveryStatus::MissingTable;
	}
	if (tableCount == 0
		|| !RangeIsValid(tableListOffset, tableCount * 8,
			declaredBinarySize)) {
		return IpDiscoveryStatus::TruncatedBinary;
	}

	// Table ID zero is the IP Discovery table.
	const uint8_t* tableInfo = binary + tableListOffset;
	if (binaryMajor == 2 && ReadLe16(tableInfo + 6) != 0)
		return IpDiscoveryStatus::BadTableSignature;
	const size_t tableOffset = ReadLe16(tableInfo);
	const uint16_t tableChecksum = ReadLe16(tableInfo + 2);
	const size_t infoTableSize = ReadLe16(tableInfo + 4);
	if (tableOffset == 0)
		return IpDiscoveryStatus::MissingTable;
	if (!RangeIsValid(tableOffset, 80, declaredBinarySize))
		return IpDiscoveryStatus::InvalidTableRange;

	const uint8_t* header = binary + tableOffset;
	if (ReadLe32(header) != kIpDiscoveryTableSignature)
		return IpDiscoveryStatus::BadTableSignature;
	const uint16_t tableVersion = ReadLe16(header + 4);
	const size_t tableSize = ReadLe16(header + 6);
	if (tableVersion != 4)
		return IpDiscoveryStatus::UnsupportedTableVersion;
	if (tableSize < 80 || (infoTableSize != 0 && tableSize != infoTableSize)
		|| !RangeIsValid(tableOffset, tableSize, declaredBinarySize)) {
		return IpDiscoveryStatus::InvalidTableRange;
	}
	if (Checksum16(header, tableSize) != tableChecksum)
		return IpDiscoveryStatus::BadTableChecksum;

	const uint16_t dieCount = ReadLe16(header + 12);
	if (dieCount == 0 || dieCount > kIpDiscoveryMaxDies)
		return IpDiscoveryStatus::InvalidDieCount;

	const bool baseAddresses64Bit = (header[78] & 1) != 0;
	const size_t addressWidth = baseAddresses64Bit ? 8 : 4;
	IpDiscoveryInfo parsed = {};
	parsed.binaryVersionMajor = binaryMajor;
	parsed.binaryVersionMinor = binaryMinor;
	parsed.tableVersion = tableVersion;
	parsed.dieCount = dieCount;
	parsed.baseAddresses64Bit = baseAddresses64Bit;

	const size_t tableEnd = tableOffset + tableSize;
	for (size_t dieIndex = 0; dieIndex < dieCount; ++dieIndex) {
		const size_t dieInfoOffset = tableOffset + 14 + dieIndex * 4;
		const uint16_t expectedDieId = ReadLe16(binary + dieInfoOffset);
		const size_t dieOffset = ReadLe16(binary + dieInfoOffset + 2);
		if (!RangeIsValid(dieOffset, 4, tableEnd)
			|| dieOffset < tableOffset + 80) {
			return IpDiscoveryStatus::InvalidDieOffset;
		}
		const uint16_t dieId = ReadLe16(binary + dieOffset);
		const uint16_t ipCount = ReadLe16(binary + dieOffset + 2);
		if (dieId != expectedDieId)
			return IpDiscoveryStatus::InvalidDieId;

		size_t ipOffset = dieOffset + 4;
		for (size_t ipIndex = 0; ipIndex < ipCount; ++ipIndex) {
			if (!RangeIsValid(ipOffset, 8, tableEnd))
				return IpDiscoveryStatus::TruncatedIpRecord;
			const uint8_t* record = binary + ipOffset;
			const uint16_t hardwareId = ReadLe16(record);
			const uint8_t instance = record[2];
			const uint8_t baseCount = record[3];
			if (hardwareId >= 300 || instance >= 48
				|| baseCount > kIpDiscoveryMaxBaseAddresses) {
				return IpDiscoveryStatus::InvalidIpRecord;
			}
			if (parsed.ipCount >= kIpDiscoveryMaxEntries)
				return IpDiscoveryStatus::TooManyEntries;

			const size_t recordSize = 8 + (size_t)baseCount * addressWidth;
			if (!RangeIsValid(ipOffset, recordSize, tableEnd))
				return IpDiscoveryStatus::TruncatedIpRecord;

			DiscoveredIp& ip = parsed.ips[parsed.ipCount++];
			ip.hardwareId = hardwareId;
			ip.dieId = (uint8_t)dieId;
			ip.instance = instance;
			ip.major = record[4];
			ip.minor = record[5];
			ip.revision = record[6];
			ip.subRevision = record[7] & 0x0f;
			ip.variant = (record[7] >> 4) & 0x0f;
			ip.baseAddressCount = baseCount;
			for (size_t address = 0; address < baseCount; ++address) {
				const uint8_t* addressBytes = record + 8
					+ address * addressWidth;
				ip.baseAddresses[address] = baseAddresses64Bit
					? ReadLe64(addressBytes) : ReadLe32(addressBytes);
			}
			ipOffset += recordSize;
		}
	}

	*result = parsed;
	return IpDiscoveryStatus::Ok;
}


bool
FindDiscoveredIp(const IpDiscoveryInfo& info, uint16_t hardwareId,
	uint8_t dieId, uint8_t instance, DiscoveredIp* result)
{
	if (result == nullptr)
		return false;
	const DiscoveredIp* match = nullptr;
	for (size_t i = 0; i < info.ipCount; ++i) {
		const DiscoveredIp& ip = info.ips[i];
		if (ip.hardwareId != hardwareId || ip.dieId != dieId
			|| ip.instance != instance) {
			continue;
		}
		if (match != nullptr)
			return false;
		match = &ip;
	}
	if (match == nullptr)
		return false;
	*result = *match;
	return true;
}


bool
FindDcn401DisplayIp(const IpDiscoveryInfo& info, uint8_t dieId,
	uint8_t instance, DiscoveredIp* result)
{
	return FindDiscoveredIp(info, kDcn401DisplayHardwareId, dieId,
		instance, result);
}



RegisterOffsetStatus
BuildDcn401RegisterOffsets(const IpDiscoveryInfo& info, uint8_t dieId,
	uint8_t instance, uint32_t* offsets, size_t offsetCapacity,
	size_t* offsetCount)
{
	if (offsetCount == nullptr)
		return RegisterOffsetStatus::InvalidArgument;
	*offsetCount = 0;
	if (offsets == nullptr && offsetCapacity != 0)
		return RegisterOffsetStatus::InvalidArgument;

	DiscoveredIp displayIp = {};
	if (!FindDcn401DisplayIp(info, dieId, instance, &displayIp))
		return RegisterOffsetStatus::DisplayIpNotFound;
	if (displayIp.baseAddressCount == 0)
		return RegisterOffsetStatus::NoBaseAddresses;
	if (offsetCapacity < displayIp.baseAddressCount)
		return RegisterOffsetStatus::BufferTooSmall;
	if (offsets == nullptr)
		return RegisterOffsetStatus::InvalidArgument;

	for (size_t i = 0; i < displayIp.baseAddressCount; ++i) {
		const uint64_t base = displayIp.baseAddresses[i];
		if (info.baseAddresses64Bit) {
			// Linux AMDGPU stores the low 30 dword-address bits in
			// reg_offset[]; high address bits use ASIC-specific encoding.
			offsets[i] = (uint32_t)base & 0x3fffffffU;
		} else {
			if (base > UINT32_MAX)
				return RegisterOffsetStatus::InvalidArgument;
			offsets[i] = (uint32_t)base;
		}
	}
	*offsetCount = displayIp.baseAddressCount;
	return RegisterOffsetStatus::Ok;
}



MmhubRegisterBaseStatus
BuildMmhubRegisterBaseOffset(const IpDiscoveryInfo& info, uint8_t dieId,
	uint8_t instance, uint32_t* baseOffset)
{
	if (baseOffset == nullptr)
		return MmhubRegisterBaseStatus::InvalidArgument;

	DiscoveredIp mmhub = {};
	if (!FindDiscoveredIp(info, kMmhubHardwareId, dieId, instance, &mmhub))
		return MmhubRegisterBaseStatus::MmhubIpNotFound;
	if (mmhub.baseAddressCount == 0)
		return MmhubRegisterBaseStatus::NoBaseAddresses;
	if (mmhub.baseAddressCount <= 2)
		return MmhubRegisterBaseStatus::InsufficientBaseAddresses;

	const uint64_t base = mmhub.baseAddresses[2];
	uint32_t normalized = 0;
	if (info.baseAddresses64Bit) {
		normalized = static_cast<uint32_t>(base) & 0x3fffffffU;
	} else {
		if (base > UINT32_MAX)
			return MmhubRegisterBaseStatus::InvalidBaseAddress;
		normalized = static_cast<uint32_t>(base);
	}
	if (normalized > UINT32_MAX - 0x0101U)
		return MmhubRegisterBaseStatus::InvalidBaseAddress;

	*baseOffset = normalized;
	return MmhubRegisterBaseStatus::Ok;
}


Mp0RegisterBaseStatus
BuildMp0RegisterBaseOffset(const IpDiscoveryInfo& info, uint8_t dieId,
	uint8_t instance, uint32_t* baseOffset)
{
	if (baseOffset == nullptr)
		return Mp0RegisterBaseStatus::InvalidArgument;

	DiscoveredIp mp0 = {};
	if (!FindDiscoveredIp(info, kMp0HardwareId, dieId, instance, &mp0))
		return Mp0RegisterBaseStatus::Mp0IpNotFound;
	if (mp0.baseAddressCount == 0)
		return Mp0RegisterBaseStatus::NoBaseAddresses;

	const uint64_t base = mp0.baseAddresses[0];
	uint32_t normalized = 0;
	if (info.baseAddresses64Bit) {
		// Match Linux amdgpu_discovery_reg_base_init(): 64-bit
		// base addresses carry ASIC-specific upper bits; the common
		// SOC15 register offset retains the low 30 dword-address bits.
		normalized = static_cast<uint32_t>(base) & 0x3fffffffU;
	} else {
		if (base > UINT32_MAX)
			return Mp0RegisterBaseStatus::InvalidBaseAddress;
		normalized = static_cast<uint32_t>(base);
	}

	*baseOffset = normalized;
	return Mp0RegisterBaseStatus::Ok;
}


} // namespace amdgpu_rdna4
