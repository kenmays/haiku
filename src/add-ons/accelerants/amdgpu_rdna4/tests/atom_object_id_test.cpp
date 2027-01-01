#include "../kernel/atom_object_id.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	AtomBiosObjectId object = {};
	uint8_t transmitter = 0xff;

	// Encoder type 2, enum 1/2, internal UNIPHY A/B.
	assert(DecodeAtomBiosObjectId(0x211e, &object) == AtomObjectIdStatus::Ok);
	assert(object.objectType == kAtomObjectTypeEncoder);
	assert(object.enumId == 1 && object.objectId == 0x1e);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::Ok);
	assert(transmitter == 0);

	assert(DecodeAtomBiosObjectId(0x221e, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::Ok);
	assert(transmitter == 1);

	// Internal UNIPHY1 maps to C/D.
	assert(DecodeAtomBiosObjectId(0x2120, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::Ok);
	assert(transmitter == 2);
	assert(DecodeAtomBiosObjectId(0x2220, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::Ok);
	assert(transmitter == 3);

	// UNIPHY E/F/G are known internal encoders but not present in the
	// four-instance DCN401 register arrays.
	assert(DecodeAtomBiosObjectId(0x2121, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::UnsupportedDcn401Transmitter);
	assert(DecodeAtomBiosObjectId(0x2125, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::UnsupportedDcn401Transmitter);

	assert(DecodeAtomBiosObjectId(0x3105, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::NotEncoderObject);
	assert(DecodeAtomBiosObjectId(0x2117, &object) == AtomObjectIdStatus::Ok);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, &transmitter)
		== AtomObjectIdStatus::NotInternalEncoder);

	assert(DecodeAtomBiosObjectId(0x811e, &object)
		== AtomObjectIdStatus::InvalidReservedBits);
	assert(DecodeAtomBiosObjectId(0x201e, &object)
		== AtomObjectIdStatus::InvalidEnumId);
	assert(DecodeAtomBiosObjectId(0, &object)
		== AtomObjectIdStatus::InvalidArgument);
	assert(DecodeAtomBiosObjectId(0x211e, nullptr)
		== AtomObjectIdStatus::InvalidArgument);
	assert(MapAtomInternalEncoderToDcn401Transmitter(object, nullptr)
		== AtomObjectIdStatus::InvalidArgument);

	return 0;
}
