#include "dp_fec.h"

namespace amdgpu_rdna4 {

DpFecController::DpFecController(DpAuxChannel& aux, DpFecSourceOps& source)
	:
	fAux(aux),
	fSource(source)
{
}


DpFecResult
DpFecController::ReadStatus(uint8_t* status)
{
	if (status == nullptr)
		return DpFecResult::InvalidArgument;
	return fAux.NativeRead(kDpFecStatusAddress, status, 1) == DpAuxStatus::Ok
		? DpFecResult::Ok : DpFecResult::AuxError;
}


DpFecResult
DpFecController::WriteSinkReady(bool ready)
{
	const uint8_t value = ready ? kDpFecReady : 0;
	return fAux.NativeWrite(kDpFecConfigurationAddress, &value, 1)
		== DpAuxStatus::Ok ? DpFecResult::Ok : DpFecResult::AuxError;
}



DpFecResult
DpFecController::ClearStatusFlags()
{
	const uint8_t clearFlags = kDpFecDecodeEnabledDetected
		| kDpFecDecodeDisabledDetected;
	return fAux.NativeWrite(kDpFecStatusAddress, &clearFlags, 1)
		== DpAuxStatus::Ok ? DpFecResult::Ok : DpFecResult::AuxError;
}



DpFecResult
DpFecController::WaitForStatus(uint8_t mask, uint32_t maxPolls,
	uint32_t pollIntervalUs, DpFecResult timeoutResult)
{
	for (uint32_t poll = 0; poll < maxPolls; ++poll) {
		uint8_t status = 0;
		DpFecResult result = ReadStatus(&status);
		if (result != DpFecResult::Ok)
			return result;
		const uint8_t detectedMask = kDpFecDecodeEnabledDetected
			| kDpFecDecodeDisabledDetected;
		if ((status & detectedMask) == detectedMask)
			return DpFecResult::InvalidStatus;
		if ((status & mask) != 0)
			return DpFecResult::Ok;
		if (poll + 1 < maxPolls)
			fSource.DelayMicroseconds(pollIntervalUs);
	}
	return timeoutResult;
}


DpFecResult
DpFecController::Enable(uint32_t maxPolls, uint32_t pollIntervalUs)
{
	if (maxPolls == 0 || pollIntervalUs == 0)
		return DpFecResult::InvalidArgument;

	uint8_t capability = 0;
	if (fAux.NativeRead(kDpFecCapabilityAddress, &capability, 1)
		!= DpAuxStatus::Ok) {
		return DpFecResult::AuxError;
	}
	if ((capability & kDpFecCapable) == 0)
		return DpFecResult::NotSupported;

	DpFecResult result = WriteSinkReady(true);
	if (result != DpFecResult::Ok)
		return result;

	// The sink's detected bits are write-one-to-clear.
	if (ClearStatusFlags() != DpFecResult::Ok) {
		(void)WriteSinkReady(false);
		return DpFecResult::AuxError;
	}

	if (!fSource.SetSourceFecEnabled(true)) {
		(void)WriteSinkReady(false);
		return DpFecResult::SourceError;
	}

	result = WaitForStatus(kDpFecDecodeEnabledDetected, maxPolls,
		pollIntervalUs, DpFecResult::EnableTimeout);
	if (result != DpFecResult::Ok) {
		(void)fSource.SetSourceFecEnabled(false);
		(void)WriteSinkReady(false);
		return result;
	}
	return DpFecResult::Ok;
}


DpFecResult
DpFecController::Disable(uint32_t maxPolls, uint32_t pollIntervalUs)
{
	if (maxPolls == 0 || pollIntervalUs == 0)
		return DpFecResult::InvalidArgument;

	DpFecResult result = ClearStatusFlags();
	if (result != DpFecResult::Ok)
		return result;

	if (!fSource.SetSourceFecEnabled(false))
		return DpFecResult::SourceError;

	result = WriteSinkReady(false);
	if (result != DpFecResult::Ok)
		return result;

	return WaitForStatus(kDpFecDecodeDisabledDetected, maxPolls,
		pollIntervalUs, DpFecResult::DisableTimeout);
}

} // namespace amdgpu_rdna4
