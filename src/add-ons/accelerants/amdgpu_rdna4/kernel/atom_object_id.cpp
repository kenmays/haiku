#include "atom_object_id.h"

namespace amdgpu_rdna4 {

AtomObjectIdStatus
DecodeAtomBiosObjectId(uint16_t rawObjectId, AtomBiosObjectId* result)
{
	if (result == nullptr || rawObjectId == 0)
		return AtomObjectIdStatus::InvalidArgument;
	if ((rawObjectId & kAtomObjectReservedMask) != 0)
		return AtomObjectIdStatus::InvalidReservedBits;

	AtomBiosObjectId decoded = {};
	decoded.raw = rawObjectId;
	decoded.objectType = (rawObjectId & kAtomObjectTypeMask) >> 12;
	decoded.enumId = (rawObjectId & kAtomObjectEnumIdMask) >> 8;
	decoded.objectId = rawObjectId & kAtomObjectIdMask;
	if (decoded.enumId == 0)
		return AtomObjectIdStatus::InvalidEnumId;
	*result = decoded;
	return AtomObjectIdStatus::Ok;
}


AtomObjectIdStatus
MapAtomInternalEncoderToDcn401Transmitter(const AtomBiosObjectId& objectId,
	uint8_t* transmitterIndex)
{
	if (transmitterIndex == nullptr)
		return AtomObjectIdStatus::InvalidArgument;
	if (objectId.objectType != kAtomObjectTypeEncoder)
		return AtomObjectIdStatus::NotEncoderObject;

	uint8_t transmitter = 0xff;
	switch (objectId.objectId) {
		case kAtomEncoderObjectInternalUniphy:
			if (objectId.enumId == 1)
				transmitter = 0; // UNIPHY A
			else if (objectId.enumId == 2)
				transmitter = 1; // UNIPHY B
			break;
		case kAtomEncoderObjectInternalUniphy1:
			if (objectId.enumId == 1)
				transmitter = 2; // UNIPHY C
			else if (objectId.enumId == 2)
				transmitter = 3; // UNIPHY D
			break;
		case kAtomEncoderObjectInternalUniphy2:
		case kAtomEncoderObjectInternalUniphy3:
			return AtomObjectIdStatus::UnsupportedDcn401Transmitter;
		default:
			return AtomObjectIdStatus::NotInternalEncoder;
	}
	if (transmitter == 0xff)
		return AtomObjectIdStatus::NotInternalEncoder;
	*transmitterIndex = transmitter;
	return AtomObjectIdStatus::Ok;
}

} // namespace amdgpu_rdna4
