#include "dp21_caps_aux.h"

namespace amdgpu_rdna4 {

Dp21CapabilityReadStatus
ReadDp21Capabilities(DpAuxChannel& aux, uint8_t sourceRates,
	Dp21Capabilities* capabilities)
{
	if (capabilities == nullptr)
		return Dp21CapabilityReadStatus::InvalidArgument;

	uint8_t channelCodingCapability = 0;
	if (aux.NativeRead(kDpcdMainLinkChannelCoding,
			&channelCodingCapability, 1) != DpAuxStatus::Ok) {
		return Dp21CapabilityReadStatus::AuxError;
	}
	if ((channelCodingCapability & kDpCapAnsi128b132b) == 0) {
		*capabilities = {};
		return Dp21CapabilityReadStatus::Unsupported;
	}

	uint8_t uhbrRegisters[3] = {};
	if (aux.NativeRead(kDpcdUhbrSupportedRates, uhbrRegisters,
			sizeof(uhbrRegisters)) != DpAuxStatus::Ok) {
		return Dp21CapabilityReadStatus::AuxError;
	}

	Dp21SinkRegisters sink = {};
	sink.channelCodingCapability = channelCodingCapability;
	sink.channelCodingCapabilityRead = true;
	sink.supportedRates = uhbrRegisters[0];
	sink.trainingAuxInterval = uhbrRegisters[1];
	sink.cableAttributes = uhbrRegisters[2];
	sink.cableAttributesRead = true;

	const Dp21Status status =
		DecodeDp21Capabilities(sink, sourceRates, capabilities);
	return status == Dp21Status::Ok
		? Dp21CapabilityReadStatus::Ok
		: Dp21CapabilityReadStatus::Unsupported;
}

} // namespace amdgpu_rdna4
