#include "atom_object_info.h"

namespace amdgpu_rdna4 {

namespace {

static uint16_t
ReadLe16(const uint8_t* data)
{
	return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static bool
RangeIsValid(size_t offset, size_t length, size_t limit)
{
	return offset <= limit && length <= limit - offset;
}

static bool
IsValidRecordOffset(uint16_t offset, size_t pathArrayEnd, size_t tableSize)
{
	return offset == 0
		|| ((size_t)offset >= pathArrayEnd && (size_t)offset < tableSize);
}

} // anonymous namespace


AtomObjectInfoStatus
ParseAtomDisplayObjectInfo(const uint8_t* biosImage, size_t biosSize,
	size_t tableOffset, AtomDisplayObjectInfo* result)
{
	if (biosImage == nullptr || result == nullptr)
		return AtomObjectInfoStatus::InvalidArgument;
	if (!RangeIsValid(tableOffset, kAtomDisplayObjectInfoHeaderSize,
		biosSize)) {
		return AtomObjectInfoStatus::TruncatedHeader;
	}

	const uint8_t* table = biosImage + tableOffset;
	const size_t tableSize = ReadLe16(table);
	const uint8_t majorVersion = table[2] & 0x3f;
	const uint8_t minorVersion = table[3] & 0x3f;
	if (tableSize < kAtomDisplayObjectInfoHeaderSize
		|| !RangeIsValid(tableOffset, tableSize, biosSize)) {
		return AtomObjectInfoStatus::InvalidTableSize;
	}
	if (majorVersion != 1 || (minorVersion != 4 && minorVersion != 5))
		return AtomObjectInfoStatus::UnsupportedTableVersion;

	const uint8_t pathCount = table[6];
	if (pathCount > kAtomDisplayObjectInfoMaxPaths)
		return AtomObjectInfoStatus::TooManyPaths;

	const size_t pathBytes = (size_t)pathCount
		* kAtomDisplayObjectPathSize;
	if (!RangeIsValid(kAtomDisplayObjectInfoHeaderSize, pathBytes,
		tableSize)) {
		return AtomObjectInfoStatus::TruncatedPathArray;
	}
	const size_t pathArrayEnd = kAtomDisplayObjectInfoHeaderSize + pathBytes;

	AtomDisplayObjectInfo parsed = {};
	parsed.tableMajorVersion = majorVersion;
	parsed.tableMinorVersion = minorVersion;
	parsed.tableSize = (uint16_t)tableSize;
	parsed.supportedDevices = ReadLe16(table + 4);
	parsed.pathCount = pathCount;

	for (size_t i = 0; i < pathCount; ++i) {
		const uint8_t* record = table + kAtomDisplayObjectInfoHeaderSize
			+ i * kAtomDisplayObjectPathSize;
		AtomDisplayPath& path = parsed.paths[i] = {};
		path.displayObjectId = ReadLe16(record);
		path.displayRecordOffset = ReadLe16(record + 2);
		path.encoderObjectId = ReadLe16(record + 4);
		path.pathLayoutVersion = minorVersion == 4 ? 2 : 3;
		path.deviceTag = ReadLe16(record + 12);

		if (path.displayObjectId == 0)
			return AtomObjectInfoStatus::InvalidDisplayObjectId;

		if (minorVersion == 4) {
			path.externalEncoderObjectId = ReadLe16(record + 6);
			path.encoderRecordOffset = ReadLe16(record + 8);
			path.externalEncoderRecordOffset = ReadLe16(record + 10);
			path.priorityId = record[14];

			// Generic paths have no encoder object. An external second
			// encoder without a first encoder is not a valid v2 path.
			if (path.encoderObjectId == 0
				&& path.externalEncoderObjectId != 0) {
				return AtomObjectInfoStatus::InvalidPathRecord;
			}
			if (!IsValidRecordOffset(path.encoderRecordOffset,
					pathArrayEnd, tableSize)
				|| !IsValidRecordOffset(path.externalEncoderRecordOffset,
					pathArrayEnd, tableSize)) {
				return AtomObjectInfoStatus::InvalidRecordOffset;
			}
		} else {
			// v3 has no external encoder ID or encoder record offsets.
			// The fields at 6, 8, 10 and 14 are reserved/USB-C-specific.
			path.externalEncoderObjectId = 0;
			path.encoderRecordOffset = 0;
			path.externalEncoderRecordOffset = 0;
			path.priorityId = 0;
		}

		if (!IsValidRecordOffset(path.displayRecordOffset, pathArrayEnd,
			tableSize)) {
			return AtomObjectInfoStatus::InvalidRecordOffset;
		}
	}

	*result = parsed;
	return AtomObjectInfoStatus::Ok;
}

} // namespace amdgpu_rdna4
