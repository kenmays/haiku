#include "../kernel/atom_object_info.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

static void
WriteLe16(uint8_t* data, uint16_t value)
{
	data[0] = (uint8_t)value;
	data[1] = (uint8_t)(value >> 8);
}

int
main()
{
	uint8_t bios[128] = {};
	AtomDisplayObjectInfo info = {};

	// ATOM display_object_info_table v1.4, two 16-byte v2 paths.
	WriteLe16(bios + 8, 64);
	bios[10] = 1;
	bios[11] = 4;
	WriteLe16(bios + 12, 0x00ff);
	bios[14] = 2;
	// Connector 0x100, internal encoder first, external second.
	WriteLe16(bios + 16, 0x100);
	WriteLe16(bios + 18, 48);
	WriteLe16(bios + 20, 0x20);
	WriteLe16(bios + 22, 0x21);
	WriteLe16(bios + 24, 52);
	WriteLe16(bios + 26, 56);
	WriteLe16(bios + 28, 0x0008);
	bios[30] = 3;
	// Generic display path with encoder object ID zero.
	WriteLe16(bios + 32, 0x200);
	WriteLe16(bios + 34, 0);
	WriteLe16(bios + 36, 0);
	WriteLe16(bios + 38, 0);
	WriteLe16(bios + 40, 0);
	WriteLe16(bios + 42, 0);
	WriteLe16(bios + 44, 0x0010);

	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::Ok);
	assert(info.tableMajorVersion == 1);
	assert(info.tableMinorVersion == 4);
	assert(info.tableSize == 64);
	assert(info.supportedDevices == 0x00ff);
	assert(info.pathCount == 2);
	assert(info.paths[0].pathLayoutVersion == 2);
	assert(info.paths[0].displayObjectId == 0x100);
	assert(info.paths[0].encoderObjectId == 0x20);
	assert(info.paths[0].externalEncoderObjectId == 0x21);
	assert(info.paths[0].displayRecordOffset == 48);
	assert(info.paths[0].encoderRecordOffset == 52);
	assert(info.paths[0].externalEncoderRecordOffset == 56);
	assert(info.paths[0].priorityId == 3);
	assert(info.paths[1].encoderObjectId == 0);

	// The parsed v2 connector path resolves through the second (internal)
	// encoder object ID, while the generic path remains non-routable.
	const AtomInternalEncoderRoute internalRoute[] = {{0x21, 0, 1, 0}};
	const Dcn401RoutingLimits limits = {4, 4, 4};
	Dcn401ConnectorRoute connectorRoute = {};
	assert(ResolveDcn401ConnectorRoute(info.paths[0].displayObjectId,
		info.paths, info.pathCount, internalRoute, 1, limits,
		&connectorRoute) == AtomTopologyStatus::Ok);
	assert(connectorRoute.encoderObjectId == 0x21);
	assert(ResolveDcn401ConnectorRoute(info.paths[1].displayObjectId,
		info.paths, info.pathCount, internalRoute, 1, limits,
		&connectorRoute) == AtomTopologyStatus::InvalidPathRecord);


	// Bounded object-record decoding for connector AUX/HPD LUTs and both
	// encoder capability records in a v1.4 table.
	memset(bios, 0, sizeof(bios));
	WriteLe16(bios + 8, 96);
	bios[10] = 1;
	bios[11] = 4;
	bios[14] = 1;
	WriteLe16(bios + 16, 0x500);
	WriteLe16(bios + 18, 32);
	WriteLe16(bios + 20, 0x50);
	WriteLe16(bios + 22, 0x51);
	WriteLe16(bios + 24, 64);
	WriteLe16(bios + 26, 80);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::Ok);
	assert(info.recordAreaOffset == 24);

	uint8_t* table = bios + 8;
	// Direct HPD and I2C records, followed by optional external-connector
	// HPD/AUX LUT records and the list terminator.
	table[32] = 2;
	table[33] = 4;
	table[34] = 0x06;
	table[35] = 1;
	table[36] = 1;
	table[37] = 4;
	table[38] = 0x82;
	table[39] = 0;
	table[40] = kAtomConnectorHpdPinLutRecordType;
	table[41] = 10;
	for (uint8_t i = 0; i < 8; ++i)
		table[42 + i] = (uint8_t)(0x10 + i);
	table[50] = kAtomConnectorAuxDdcLutRecordType;
	table[51] = 10;
	for (uint8_t i = 0; i < 8; ++i)
		table[52 + i] = (uint8_t)(0x20 + i);
	table[60] = kAtomRecordEndType;
	table[61] = 0;

	// Encoder caps records are attached to each encoder path's record offset.
	table[64] = kAtomEncoderCapsRecordType;
	table[65] = 6;
	WriteLe16(table + 66, 0x00f0);
	WriteLe16(table + 68, 0x0001);
	table[70] = kAtomRecordEndType;
	table[71] = 0;
	table[80] = kAtomEncoderCapsRecordType;
	table[81] = 6;
	WriteLe16(table + 82, 0x0020);
	WriteLe16(table + 84, 0x0001);
	table[86] = kAtomRecordEndType;
	table[87] = 0;

	AtomConnectorHpdInfo hpdInfo = {};
	assert(DecodeAtomConnectorHpdInfo(table, info.tableSize, info,
		info.paths[0], &hpdInfo) == AtomObjectRecordStatus::Ok);
	assert(hpdInfo.pinId == 0x06 && hpdInfo.pluginPinState == 1);
	AtomConnectorI2cInfo i2cInfo = {};
	assert(DecodeAtomConnectorI2cInfo(table, info.tableSize, info,
		info.paths[0], &i2cInfo) == AtomObjectRecordStatus::Ok);
	assert(i2cInfo.i2cId == 0x92 && i2cInfo.slaveAddress == 0);

	AtomI2cIdConfig i2cConfig = {};
	DecodeAtomI2cIdConfig(i2cInfo.i2cId, &i2cConfig);
	assert(i2cConfig.rawId == 0x92);
	assert(i2cConfig.present && i2cConfig.hardwareCapable);
	assert(i2cConfig.hardwareEngineId == 1 && i2cConfig.lineMux == 2);
	assert(i2cConfig.softwareI2cId == 0);
	DecodeAtomI2cIdConfig(0x45, &i2cConfig);
	assert(i2cConfig.present && !i2cConfig.hardwareCapable);
	assert(i2cConfig.softwareI2cId == 0x45);
	assert(i2cConfig.hardwareEngineId == 0 && i2cConfig.lineMux == 0);
	DecodeAtomI2cIdConfig(0, &i2cConfig);
	assert(!i2cConfig.present);
	DecodeAtomI2cIdConfig(0x92, nullptr);


	AtomConnectorLut hpd = {};
	assert(DecodeAtomConnectorLut(table, info.tableSize, info, info.paths[0],
		kAtomConnectorHpdPinLutRecordType, &hpd) == AtomObjectRecordStatus::Ok);
	assert(hpd.map[0] == 0x10 && hpd.map[7] == 0x17);
	AtomConnectorLut aux = {};
	assert(DecodeAtomConnectorLut(table, info.tableSize, info, info.paths[0],
		kAtomConnectorAuxDdcLutRecordType, &aux) == AtomObjectRecordStatus::Ok);
	assert(aux.map[0] == 0x20 && aux.map[7] == 0x27);

	AtomEncoderCapabilities encoderCaps = {};
	assert(DecodeAtomEncoderCapabilities(table, info.tableSize, info,
		info.paths[0], 0x50, &encoderCaps) == AtomObjectRecordStatus::Ok);
	assert(encoderCaps.flags == 0x000100f0);
	assert(DecodeAtomEncoderCapabilities(table, info.tableSize, info,
		info.paths[0], 0x51, &encoderCaps) == AtomObjectRecordStatus::Ok);
	assert(encoderCaps.flags == 0x00010020);

	// Missing records and malformed/truncated record headers fail closed.
	assert(FindAtomObjectRecord(table, info.tableSize, info.recordAreaOffset,
		32, 99, 2, nullptr) == AtomObjectRecordStatus::InvalidArgument);
	AtomObjectRecordView recordView = {};
	assert(FindAtomObjectRecord(table, info.tableSize, info.recordAreaOffset,
		32, 99, 2, &recordView) == AtomObjectRecordStatus::RecordNotFound);
	table[33] = 1;
	assert(FindAtomObjectRecord(table, info.tableSize, info.recordAreaOffset,
		32, kAtomConnectorHpdPinLutRecordType, 10, &recordView)
		== AtomObjectRecordStatus::InvalidRecordSize);
	table[33] = 4;
	assert(FindAtomObjectRecord(table, info.tableSize, info.recordAreaOffset,
		32, kAtomConnectorHpdPinLutRecordType, 11, &recordView)
		== AtomObjectRecordStatus::RecordTooSmall);


	// v1.5 / path v3 has no external encoder or encoder-record offsets.
	memset(bios, 0, sizeof(bios));
	WriteLe16(bios + 8, 40);
	bios[10] = 1;
	bios[11] = 5;
	WriteLe16(bios + 12, 0x1234);
	bios[14] = 1;
	WriteLe16(bios + 16, 0x300);
	WriteLe16(bios + 18, 24);
	WriteLe16(bios + 20, 0x31);
	WriteLe16(bios + 28, 0x0040);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::Ok);
	assert(info.tableMinorVersion == 5);
	assert(info.paths[0].pathLayoutVersion == 3);
	assert(info.paths[0].encoderObjectId == 0x31);
	assert(info.paths[0].externalEncoderObjectId == 0);
	assert(info.paths[0].encoderRecordOffset == 0);
	assert(info.paths[0].externalEncoderRecordOffset == 0);
	assert(info.paths[0].deviceTag == 0x0040);

	AtomEncoderCapabilities unavailableCaps = {};
	assert(DecodeAtomEncoderCapabilities(bios + 8, info.tableSize, info,
		info.paths[0], 0x31, &unavailableCaps)
		== AtomObjectRecordStatus::CapabilityRecordUnavailable);


	assert(ParseAtomDisplayObjectInfo(nullptr, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::InvalidArgument);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), sizeof(bios) - 4,
		&info) == AtomObjectInfoStatus::TruncatedHeader);

	// Unsupported table revision.
	bios[11] = 6;
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::UnsupportedTableVersion);

	// Invalid table size and path array bounds.
	bios[11] = 4;
	WriteLe16(bios + 8, 7);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::InvalidTableSize);
	WriteLe16(bios + 8, 20);
	bios[14] = 2;
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::TruncatedPathArray);

	// A v2 second encoder cannot exist without the first encoder.
	memset(bios, 0, sizeof(bios));
	WriteLe16(bios + 8, 40);
	bios[10] = 1;
	bios[11] = 4;
	bios[14] = 1;
	WriteLe16(bios + 16, 0x400);
	WriteLe16(bios + 22, 0x41);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::InvalidPathRecord);

	// Record offsets must point into the record area, not the path array.
	WriteLe16(bios + 20, 0x40);
	WriteLe16(bios + 22, 0);
	WriteLe16(bios + 24, 16);
	assert(ParseAtomDisplayObjectInfo(bios, sizeof(bios), 8, &info)
		== AtomObjectInfoStatus::InvalidRecordOffset);

	return 0;
}
