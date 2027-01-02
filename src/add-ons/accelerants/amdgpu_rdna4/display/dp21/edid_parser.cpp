#include "edid_parser.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kEdidHeader[8] = {
	0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00
};
static const uint8_t kCtaExtensionTag = 0x02;
static const size_t kBaseDetailedTimingOffset = 54;
static const size_t kDetailedTimingSize = 18;
static const size_t kCtaDataBlockOffset = 4;
static const uint8_t kCtaVideoDataBlockTag = 2;


static bool
HasValidChecksum(const uint8_t* block)
{
	uint8_t sum = 0;
	for (size_t i = 0; i < kEdidBlockSize; ++i)
		sum += block[i];
	return sum == 0;
}


static uint16_t
ReadLe16(const uint8_t* data)
{
	return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}


static bool
IsDuplicateTiming(const EdidInfo& info, const EdidDetailedTiming& timing)
{
	for (size_t i = 0; i < info.detailedTimingCount; ++i) {
		const EdidDetailedTiming& existing = info.detailedTimings[i];
		if (existing.pixelClockKHz == timing.pixelClockKHz
			&& existing.horizontalActive == timing.horizontalActive
			&& existing.horizontalBlanking == timing.horizontalBlanking
			&& existing.verticalActive == timing.verticalActive
			&& existing.verticalBlanking == timing.verticalBlanking
			&& existing.horizontalSyncOffset == timing.horizontalSyncOffset
			&& existing.horizontalSyncWidth == timing.horizontalSyncWidth
			&& existing.verticalSyncOffset == timing.verticalSyncOffset
			&& existing.verticalSyncWidth == timing.verticalSyncWidth
			&& existing.interlaced == timing.interlaced) {
			return true;
		}
	}
	return false;
}


static bool
AppendTiming(EdidInfo& info, const uint8_t* descriptor, bool preferred)
{
	const uint32_t pixelClock10KHz = ReadLe16(descriptor);
	if (pixelClock10KHz == 0)
		return true;

	EdidDetailedTiming timing = {};
	timing.pixelClockKHz = pixelClock10KHz * 10;

	timing.horizontalActive = descriptor[2]
		| ((uint16_t)(descriptor[4] & 0xf0) << 4);
	timing.horizontalBlanking = descriptor[3]
		| ((uint16_t)(descriptor[4] & 0x0f) << 8);
	timing.verticalActive = descriptor[5]
		| ((uint16_t)(descriptor[7] & 0xf0) << 4);
	timing.verticalBlanking = descriptor[6]
		| ((uint16_t)(descriptor[7] & 0x0f) << 8);

	timing.horizontalSyncOffset = descriptor[8]
		| ((uint16_t)(descriptor[11] & 0xc0) << 2);
	timing.horizontalSyncWidth = descriptor[9]
		| ((uint16_t)(descriptor[11] & 0x30) << 4);
	timing.verticalSyncOffset = (descriptor[10] >> 4)
		| ((uint16_t)(descriptor[11] & 0x0c) << 2);
	timing.verticalSyncWidth = (descriptor[10] & 0x0f)
		| ((uint16_t)(descriptor[11] & 0x03) << 4);

	timing.flags = descriptor[17];
	timing.preferred = preferred;
	timing.interlaced = (descriptor[17] & 0x80) != 0;

	if (timing.horizontalActive == 0 || timing.verticalActive == 0
		|| timing.horizontalBlanking == 0 || timing.verticalBlanking == 0) {
		return true;
	}

	if (IsDuplicateTiming(info, timing)) {
		if (preferred) {
			for (size_t i = 0; i < info.detailedTimingCount; ++i) {
				EdidDetailedTiming& existing = info.detailedTimings[i];
				if (existing.pixelClockKHz == timing.pixelClockKHz
					&& existing.horizontalActive == timing.horizontalActive
					&& existing.horizontalBlanking == timing.horizontalBlanking
					&& existing.verticalActive == timing.verticalActive
					&& existing.verticalBlanking == timing.verticalBlanking
					&& existing.horizontalSyncOffset == timing.horizontalSyncOffset
					&& existing.horizontalSyncWidth == timing.horizontalSyncWidth
					&& existing.verticalSyncOffset == timing.verticalSyncOffset
					&& existing.verticalSyncWidth == timing.verticalSyncWidth
					&& existing.interlaced == timing.interlaced) {
					existing.preferred = true;
					break;
				}
			}
		}
		return true;
	}

	if (info.detailedTimingCount >= kEdidMaxDetailedTimings)
		return false;

	info.detailedTimings[info.detailedTimingCount++] = timing;
	return true;
}


static bool
AppendVideoCode(EdidInfo& info, uint8_t rawCode)
{
	const uint8_t vic = rawCode & 0x7f;
	if (vic == 0)
		return true;

	for (size_t i = 0; i < info.videoCodeCount; ++i) {
		if (info.videoCodes[i].vic == vic) {
			if (rawCode & 0x80)
				info.videoCodes[i].native = true;
			return true;
		}
	}

	if (info.videoCodeCount >= kEdidMaxVideoCodes)
		return false;

	EdidVideoCode& code = info.videoCodes[info.videoCodeCount++];
	code.vic = vic;
	code.native = (rawCode & 0x80) != 0;
	return true;
}


static EdidParseStatus
ParseCtaExtension(const uint8_t* block, EdidInfo& info)
{
	if (block[0] != kCtaExtensionTag)
		return EdidParseStatus::Ok;

	const uint8_t dtdOffset = block[2];
	const size_t dataBlockEnd = dtdOffset == 0 ? 127 : dtdOffset;
	if (dataBlockEnd < kCtaDataBlockOffset || dataBlockEnd > 127)
		return EdidParseStatus::InvalidCtaOffset;

	for (size_t offset = kCtaDataBlockOffset; offset < dataBlockEnd;) {
		const uint8_t header = block[offset++];
		const uint8_t tag = header >> 5;
		const size_t payloadLength = header & 0x1f;
		if (payloadLength > dataBlockEnd - offset)
			return EdidParseStatus::InvalidCtaOffset;

		if (tag == kCtaVideoDataBlockTag) {
			for (size_t i = 0; i < payloadLength; ++i) {
				if (!AppendVideoCode(info, block[offset + i]))
					return EdidParseStatus::TooManyModes;
			}
		}
		offset += payloadLength;
	}

	if (dtdOffset != 0) {
		const uint8_t nativeDtdCount = block[3] & 0x0f;
		size_t dtdIndex = 0;
		for (size_t offset = dtdOffset;
			offset + kDetailedTimingSize <= 127;
			offset += kDetailedTimingSize, ++dtdIndex) {
			if (!AppendTiming(info, block + offset,
				dtdIndex < nativeDtdCount)) {
				return EdidParseStatus::TooManyModes;
			}
		}
	}

	return EdidParseStatus::Ok;
}

} // anonymous namespace


EdidParseStatus
ParseEdid(const uint8_t* data, size_t length, EdidInfo* info)
{
	if (data == nullptr || info == nullptr || length < kEdidBlockSize)
		return EdidParseStatus::InvalidArgument;

	for (size_t i = 0; i < sizeof(kEdidHeader); ++i) {
		if (data[i] != kEdidHeader[i])
			return EdidParseStatus::BadHeader;
	}

	const uint8_t extensionCount = data[126];
	const size_t requiredBlocks = (size_t)extensionCount + 1;
	if (requiredBlocks > length / kEdidBlockSize)
		return EdidParseStatus::Truncated;

	EdidInfo parsed = {};
	parsed.version = data[18];
	parsed.revision = data[19];
	parsed.extensionCount = extensionCount;

	for (size_t blockIndex = 0; blockIndex < requiredBlocks; ++blockIndex) {
		const uint8_t* block = data + blockIndex * kEdidBlockSize;
		if (!HasValidChecksum(block))
			return EdidParseStatus::BadChecksum;
	}

	const bool preferredTiming = (data[24] & 0x02) != 0;
	for (size_t offset = kBaseDetailedTimingOffset;
		offset + kDetailedTimingSize <= 126;
		offset += kDetailedTimingSize) {
		if (!AppendTiming(parsed, data + offset,
			preferredTiming && offset == kBaseDetailedTimingOffset)) {
			return EdidParseStatus::TooManyModes;
		}
	}

	for (size_t blockIndex = 1; blockIndex < requiredBlocks; ++blockIndex) {
		const uint8_t* block = data + blockIndex * kEdidBlockSize;
		EdidParseStatus status = ParseCtaExtension(block, parsed);
		if (status != EdidParseStatus::Ok)
			return status;
	}

	*info = parsed;
	return EdidParseStatus::Ok;
}

} // namespace amdgpu_rdna4
