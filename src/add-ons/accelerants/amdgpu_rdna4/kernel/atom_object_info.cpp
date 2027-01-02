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
	parsed.recordAreaOffset = (uint16_t)pathArrayEnd;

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


AtomObjectRecordStatus
FindAtomObjectRecord(const uint8_t* table, size_t tableSize,
	uint16_t recordAreaOffset, uint16_t recordOffset, uint8_t recordType,
	uint8_t minimumRecordSize, AtomObjectRecordView* result)
{
	if (table == nullptr || result == nullptr || recordType == kAtomRecordEndType
		|| minimumRecordSize < 2) {
		return AtomObjectRecordStatus::InvalidArgument;
	}
	if (recordOffset == 0)
		return AtomObjectRecordStatus::RecordNotFound;
	if (recordAreaOffset > tableSize || recordOffset < recordAreaOffset
		|| recordOffset >= tableSize) {
		return AtomObjectRecordStatus::InvalidRecordOffset;
	}

	size_t offset = recordOffset;
	for (size_t i = 0; i < kAtomObjectRecordMaxCount; ++i) {
		if (!RangeIsValid(offset, 2, tableSize))
			return AtomObjectRecordStatus::TruncatedRecordHeader;
		const uint8_t type = table[offset];
		const uint8_t size = table[offset + 1];
		if (type == kAtomRecordEndType || size == 0)
			return AtomObjectRecordStatus::RecordNotFound;
		if (size < 2 || !RangeIsValid(offset, size, tableSize))
			return AtomObjectRecordStatus::InvalidRecordSize;
		if (type == recordType) {
			if (size < minimumRecordSize)
				return AtomObjectRecordStatus::RecordTooSmall;
			AtomObjectRecordView view = {};
			view.offset = (uint16_t)offset;
			view.type = type;
			view.size = size;
			*result = view;
			return AtomObjectRecordStatus::Ok;
		}
		offset += size;
	}
	return AtomObjectRecordStatus::TooManyRecords;
}




void
DecodeAtomI2cIdConfig(uint8_t rawI2cId, AtomI2cIdConfig* result)
{
	if (result == nullptr)
		return;

	AtomI2cIdConfig decoded = {};
	decoded.rawId = rawI2cId;
	decoded.present = rawI2cId != 0;
	decoded.hardwareCapable = (rawI2cId & 0x80) != 0;
	if (decoded.hardwareCapable) {
		decoded.hardwareEngineId = (rawI2cId >> 4) & 0x07;
		decoded.lineMux = rawI2cId & 0x0f;
	} else {
		// For software I2C, bits 6:0 are an opaque GPIO/I2C identifier.
		decoded.softwareI2cId = rawI2cId & 0x7f;
	}
	*result = decoded;
}


AtomObjectRecordStatus
DecodeAtomConnectorI2cInfo(const uint8_t* table, size_t tableSize,
	const AtomDisplayObjectInfo& objectInfo, const AtomDisplayPath& path,
	AtomConnectorI2cInfo* result)
{
	if (table == nullptr || result == nullptr)
		return AtomObjectRecordStatus::InvalidArgument;
	if (objectInfo.tableSize != tableSize)
		return AtomObjectRecordStatus::InvalidArgument;
	if (path.displayRecordOffset == 0)
		return AtomObjectRecordStatus::RecordNotFound;

	AtomObjectRecordView view = {};
	const AtomObjectRecordStatus status = FindAtomObjectRecord(table,
		tableSize, objectInfo.recordAreaOffset, path.displayRecordOffset,
		1, 4, &view);
	if (status != AtomObjectRecordStatus::Ok)
		return status;

	AtomConnectorI2cInfo decoded = {};
	decoded.i2cId = table[view.offset + 2];
	decoded.slaveAddress = table[view.offset + 3];
	*result = decoded;
	return AtomObjectRecordStatus::Ok;
}


AtomObjectRecordStatus
DecodeAtomConnectorHpdInfo(const uint8_t* table, size_t tableSize,
	const AtomDisplayObjectInfo& objectInfo, const AtomDisplayPath& path,
	AtomConnectorHpdInfo* result)
{
	if (table == nullptr || result == nullptr)
		return AtomObjectRecordStatus::InvalidArgument;
	if (objectInfo.tableSize != tableSize)
		return AtomObjectRecordStatus::InvalidArgument;
	if (path.displayRecordOffset == 0)
		return AtomObjectRecordStatus::RecordNotFound;

	AtomObjectRecordView view = {};
	const AtomObjectRecordStatus status = FindAtomObjectRecord(table,
		tableSize, objectInfo.recordAreaOffset, path.displayRecordOffset,
		2, 4, &view);
	if (status != AtomObjectRecordStatus::Ok)
		return status;

	AtomConnectorHpdInfo decoded = {};
	decoded.pinId = table[view.offset + 2];
	decoded.pluginPinState = table[view.offset + 3];
	*result = decoded;
	return AtomObjectRecordStatus::Ok;
}


AtomObjectRecordStatus
DecodeAtomConnectorLut(const uint8_t* table, size_t tableSize,
	const AtomDisplayObjectInfo& objectInfo, const AtomDisplayPath& path,
	uint8_t recordType, AtomConnectorLut* result)
{
	if (table == nullptr || result == nullptr
		|| (recordType != kAtomConnectorHpdPinLutRecordType
			&& recordType != kAtomConnectorAuxDdcLutRecordType)) {
		return AtomObjectRecordStatus::InvalidArgument;
	}
	if (objectInfo.tableSize != tableSize)
		return AtomObjectRecordStatus::InvalidArgument;
	if (path.displayRecordOffset == 0)
		return AtomObjectRecordStatus::RecordNotFound;
	AtomObjectRecordView view = {};
	const AtomObjectRecordStatus status = FindAtomObjectRecord(table,
		tableSize, objectInfo.recordAreaOffset, path.displayRecordOffset,
		recordType, 10, &view);
	if (status != AtomObjectRecordStatus::Ok)
		return status;

	AtomConnectorLut decoded = {};
	for (size_t i = 0; i < 8; ++i)
		decoded.map[i] = table[view.offset + 2 + i];
	*result = decoded;
	return AtomObjectRecordStatus::Ok;
}


AtomObjectRecordStatus
DecodeAtomEncoderCapabilities(const uint8_t* table, size_t tableSize,
	const AtomDisplayObjectInfo& objectInfo, const AtomDisplayPath& path,
	uint16_t encoderObjectId, AtomEncoderCapabilities* result)
{
	if (table == nullptr || result == nullptr || encoderObjectId == 0)
		return AtomObjectRecordStatus::InvalidArgument;
	if (objectInfo.tableSize != tableSize)
		return AtomObjectRecordStatus::InvalidArgument;
	if (objectInfo.tableMinorVersion != 4 || path.pathLayoutVersion != 2)
		return AtomObjectRecordStatus::CapabilityRecordUnavailable;

	uint16_t recordOffset = 0;
	if (encoderObjectId == path.encoderObjectId)
		recordOffset = path.encoderRecordOffset;
	else if (encoderObjectId == path.externalEncoderObjectId)
		recordOffset = path.externalEncoderRecordOffset;
	else
		return AtomObjectRecordStatus::InvalidArgument;
	if (recordOffset == 0)
		return AtomObjectRecordStatus::CapabilityRecordUnavailable;

	AtomObjectRecordView view = {};
	const AtomObjectRecordStatus status = FindAtomObjectRecord(table,
		tableSize, objectInfo.recordAreaOffset, recordOffset,
		kAtomEncoderCapsRecordType, 6, &view);
	if (status != AtomObjectRecordStatus::Ok)
		return status;

	AtomEncoderCapabilities decoded = {};
	decoded.flags = (uint32_t)table[view.offset + 2]
		| ((uint32_t)table[view.offset + 3] << 8)
		| ((uint32_t)table[view.offset + 4] << 16)
		| ((uint32_t)table[view.offset + 5] << 24);
	*result = decoded;
	return AtomObjectRecordStatus::Ok;
}

} // namespace amdgpu_rdna4
