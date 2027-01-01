#include "../kernel/atom_connector_route.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	// Connector display-record list: I2C record, HPD record, terminator.
	const uint8_t table[] = {
		0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		1, 4, 0x92, 0x50,
		2, 4, 0x03, 0x01,
		0xff, 0
	};
	AtomDisplayObjectInfo objectInfo = {};
	objectInfo.tableMinorVersion = 4;
	objectInfo.tableSize = sizeof(table);
	objectInfo.recordAreaOffset = 8;
	AtomDisplayPath path = {};
	path.displayObjectId = 0x100;
	path.encoderObjectId = 0x211e; // Internal UNIPHY A.
	path.pathLayoutVersion = 2;
	path.displayRecordOffset = 8;

	AtomGpioPinLut gpioLut = {};
	gpioLut.assignmentCount = 2;
	gpioLut.assignments[0] = {0x1234, 4, 5, 0x92};
	gpioLut.assignments[1] = {0x5678, 8, 9, 0x03};

	AtomConnectorRouteInputs result = {};
	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		path, gpioLut, 4, 4, &result) == AtomConnectorRouteStatus::Ok);
	assert(result.connectorObjectId == 0x100);
	assert(result.encoderObjectId == 0x211e);
	assert(result.transmitterIndex == 0);
	assert(result.auxLineMux == 2);
	assert(result.auxChannel == 3);
	assert(result.i2cGpio.dataARegIndex == 0x1234);
	assert(result.hpdPinId == 0x03);\n\tassert(result.hpdSource == 2);
	assert(result.hpdGpio.dataARegIndex == 0x5678);

	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		path, gpioLut, 2, 4, &result)
		== AtomConnectorRouteStatus::InvalidAuxChannel);

	AtomGpioPinLut missingI2c = gpioLut;
	missingI2c.assignmentCount = 1;
	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		path, missingI2c, 4, 4, &result)
		== AtomConnectorRouteStatus::I2cGpioNotFound);

	AtomGpioPinLut missingHpd = gpioLut;
	missingHpd.assignments[1].gpioId = 0x04;
	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		path, missingHpd, 4, 4, &result)
		== AtomConnectorRouteStatus::HpdGpioNotFound);

	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		path, gpioLut, 4, 2, &result)
		== AtomConnectorRouteStatus::InvalidHpdSource);

	AtomDisplayPath unsupported = path;
	unsupported.encoderObjectId = 0x2121; // Internal UNIPHY2 / E-F.
	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		unsupported, gpioLut, 4, 4, &result)
		== AtomConnectorRouteStatus::UnsupportedTransmitter);

	AtomDisplayPath generic = path;
	generic.encoderObjectId = 0;
	assert(BuildAtomConnectorRouteInputs(table, sizeof(table), objectInfo,
		generic, gpioLut, 4, 4, &result)
		== AtomConnectorRouteStatus::InvalidPath);

	return 0;
}
