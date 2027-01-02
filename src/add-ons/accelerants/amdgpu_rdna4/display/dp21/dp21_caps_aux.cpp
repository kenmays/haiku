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

	uint8_t lttprCount = 0;
	const DpAuxStatus lttprStatus =
		aux.NativeRead(kDpcdPhyRepeaterCount, &lttprCount, 1);
	if (lttprStatus == DpAuxStatus::Ok) {
		sink.lttprCount = lttprCount;
		sink.lttprCountRead = true;
	} else if (lttprStatus != DpAuxStatus::NativeNack) {
		return Dp21CapabilityReadStatus::AuxError;
	}

	const Dp21Status status =
		DecodeDp21Capabilities(sink, sourceRates, capabilities);
	if (status == Dp21Status::LttprUnsupported)
		return Dp21CapabilityReadStatus::UnsupportedTopology;
	if (status != Dp21Status::Ok)
		return Dp21CapabilityReadStatus::Unsupported;
	// The current source-PHY implementation does not program or train a
	// retimer inside an active cable. Do not treat its sink rate mask as
	// sufficient proof that the end-to-end path is qualified.
	if (capabilities->cableType == CableTypeRetimerActive) {
		*capabilities = {};
		return Dp21CapabilityReadStatus::UnsupportedTopology;
	}
	return Dp21CapabilityReadStatus::Ok;
}

} // namespace amdgpu_rdna4
