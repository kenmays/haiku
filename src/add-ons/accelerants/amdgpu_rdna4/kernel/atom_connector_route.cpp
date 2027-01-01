#include "atom_connector_route.h"

namespace amdgpu_rdna4 {

namespace {

static AtomConnectorRouteStatus
FindInternalEncoder(uint16_t objectId, uint8_t* transmitterIndex)
{
	if (objectId == 0)
		return AtomConnectorRouteStatus::EncoderNotFound;

	AtomBiosObjectId decoded = {};
	if (DecodeAtomBiosObjectId(objectId, &decoded) != AtomObjectIdStatus::Ok)
		return AtomConnectorRouteStatus::InvalidPath;

	const AtomObjectIdStatus status =
		MapAtomInternalEncoderToDcn401Transmitter(decoded, transmitterIndex);
	if (status == AtomObjectIdStatus::Ok)
		return AtomConnectorRouteStatus::Ok;
	if (status == AtomObjectIdStatus::UnsupportedDcn401Transmitter)
		return AtomConnectorRouteStatus::UnsupportedTransmitter;
	return AtomConnectorRouteStatus::EncoderNotFound;
}

} // anonymous namespace


AtomConnectorRouteStatus
BuildAtomConnectorRouteInputs(const uint8_t* objectTable,
	size_t objectTableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomDisplayPath& path, const AtomGpioPinLut& gpioLut,
	uint8_t auxEngineCount, uint8_t hpdSourceCount,
	AtomConnectorRouteInputs* result)
{
	if (objectTable == nullptr || result == nullptr || path.displayObjectId == 0
		|| objectInfo.tableSize != objectTableSize
		|| (path.pathLayoutVersion != 2 && path.pathLayoutVersion != 3)) {
		return AtomConnectorRouteStatus::InvalidArgument;
	}
	if (auxEngineCount == 0 || auxEngineCount > kDcn401AuxChannelCount)
		return AtomConnectorRouteStatus::InvalidAuxChannel;
	if (hpdSourceCount == 0 || hpdSourceCount > kDcn401HpdSourceCount)
		return AtomConnectorRouteStatus::InvalidHpdSource;
	if (path.encoderObjectId == 0
		|| (path.pathLayoutVersion == 3
			&& (path.externalEncoderObjectId != 0
				|| path.encoderRecordOffset != 0
				|| path.externalEncoderRecordOffset != 0))) {
		return AtomConnectorRouteStatus::InvalidPath;
	}

	uint8_t firstTransmitter = 0xff;
	uint8_t secondTransmitter = 0xff;
	const AtomConnectorRouteStatus firstStatus =
		FindInternalEncoder(path.encoderObjectId, &firstTransmitter);
	const AtomConnectorRouteStatus secondStatus =
		path.externalEncoderObjectId != 0
			? FindInternalEncoder(path.externalEncoderObjectId,
				&secondTransmitter)
			: AtomConnectorRouteStatus::EncoderNotFound;

	if (firstStatus == AtomConnectorRouteStatus::UnsupportedTransmitter
		|| secondStatus == AtomConnectorRouteStatus::UnsupportedTransmitter) {
		return AtomConnectorRouteStatus::UnsupportedTransmitter;
	}
	if (firstStatus == AtomConnectorRouteStatus::InvalidPath
		|| secondStatus == AtomConnectorRouteStatus::InvalidPath) {
		return AtomConnectorRouteStatus::InvalidPath;
	}
	const bool firstIsInternal = firstStatus == AtomConnectorRouteStatus::Ok;
	const bool secondIsInternal = secondStatus == AtomConnectorRouteStatus::Ok;
	if (firstIsInternal && secondIsInternal)
		return AtomConnectorRouteStatus::AmbiguousEncoder;
	if (!firstIsInternal && !secondIsInternal)
		return AtomConnectorRouteStatus::EncoderNotFound;

	const uint16_t encoderObjectId = firstIsInternal
		? path.encoderObjectId : path.externalEncoderObjectId;
	const uint8_t transmitterIndex = firstIsInternal
		? firstTransmitter : secondTransmitter;

	AtomConnectorI2cInfo i2cInfo = {};
	if (DecodeAtomConnectorI2cInfo(objectTable, objectTableSize,
			objectInfo, path, &i2cInfo) != AtomObjectRecordStatus::Ok) {
		return AtomConnectorRouteStatus::I2cRecordUnavailable;
	}
	AtomConnectorHpdInfo hpdInfo = {};
	if (DecodeAtomConnectorHpdInfo(objectTable, objectTableSize,
			objectInfo, path, &hpdInfo) != AtomObjectRecordStatus::Ok) {
		return AtomConnectorRouteStatus::HpdRecordUnavailable;
	}

	// Linux Display Core uses i2c_id & I2C_HW_LANE_MUX as the zero-based
	// AUX/DDC line selector. DCN401's link-encoder constructor consumes a
	// one-based channel and indexes its AUX array with channel - 1.
	const uint8_t auxLineMux = i2cInfo.i2cId & 0x0f;
	if (auxLineMux >= auxEngineCount)
		return AtomConnectorRouteStatus::InvalidAuxChannel;

	AtomGpioPinAssignment i2cGpio = {};
	const AtomGpioPinLookupStatus i2cGpioStatus =
		FindAtomGpioPinAssignment(gpioLut, i2cInfo.i2cId, &i2cGpio);
	if (i2cGpioStatus == AtomGpioPinLookupStatus::NotFound)
		return AtomConnectorRouteStatus::I2cGpioNotFound;
	if (i2cGpioStatus != AtomGpioPinLookupStatus::Ok)
		return AtomConnectorRouteStatus::AmbiguousGpioId;

	// AMD Display Core maps the AtomBIOS HPD GPIO UID to the DCN HPD
	// source with UID - 1. Bound it by the runtime resource pool.
	if (hpdInfo.pinId == 0 || hpdInfo.pinId > hpdSourceCount)
		return AtomConnectorRouteStatus::InvalidHpdSource;

	AtomGpioPinAssignment hpdGpio = {};
	const AtomGpioPinLookupStatus hpdGpioStatus =
		FindAtomGpioPinAssignment(gpioLut, hpdInfo.pinId, &hpdGpio);
	if (hpdGpioStatus == AtomGpioPinLookupStatus::NotFound)
		return AtomConnectorRouteStatus::HpdGpioNotFound;
	if (hpdGpioStatus != AtomGpioPinLookupStatus::Ok)
		return AtomConnectorRouteStatus::AmbiguousGpioId;

	AtomConnectorRouteInputs decoded = {};
	decoded.connectorObjectId = path.displayObjectId;
	decoded.encoderObjectId = encoderObjectId;
	decoded.transmitterIndex = transmitterIndex;
	decoded.auxLineMux = auxLineMux;
	decoded.auxChannel = auxLineMux + 1;
	decoded.i2cGpio = i2cGpio;
	decoded.hpdGpio = hpdGpio;
	decoded.hpdPinId = hpdInfo.pinId;
	decoded.hpdSource = hpdInfo.pinId - 1;
	*result = decoded;
	return AtomConnectorRouteStatus::Ok;
}

} // namespace amdgpu_rdna4
