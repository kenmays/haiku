#include "dp_fec.h"

namespace amdgpu_rdna4 {

DpFecController::DpFecController(DpAuxChannel& aux, DpFecSourceOps& source)
	:
	fAux(aux),
	fSource(source),
	fState(DpFecState::NotReady)
{
}


DpFecState
DpFecController::State() const
{
	return fState;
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


void
DpFecController::Rollback()
{
	(void)fSource.SetSourceFecEnabled(false);
	(void)fSource.SetSourceFecReady(false);
	(void)WriteSinkReady(false);
	fState = DpFecState::NotReady;
}


DpFecResult
DpFecController::Prepare()
{
	if (fState == DpFecState::Ready || fState == DpFecState::Enabled)
		return DpFecResult::Ok;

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

	// Clear any previous detection event after advertising FEC_READY.
	if (ClearStatusFlags() != DpFecResult::Ok) {
		(void)WriteSinkReady(false);
		return DpFecResult::AuxError;
	}

	if (!fSource.SetSourceFecReady(true)) {
		(void)WriteSinkReady(false);
		return DpFecResult::SourceError;
	}
	fState = DpFecState::Ready;
	return DpFecResult::Ok;
}


DpFecResult
DpFecController::EnableAfterTraining(uint32_t maxPolls,
	uint32_t pollIntervalUs)
{
	if (fState != DpFecState::Ready || maxPolls == 0
		|| pollIntervalUs == 0) {
		return DpFecResult::InvalidArgument;
	}

	// DP requires at least 1000 link-layer symbols after training before FEC
	// enable. Seven microseconds covers this even at 1-lane RBR.
	fSource.DelayMicroseconds(7);
	if (!fSource.SetSourceFecEnabled(true)) {
		Rollback();
		return DpFecResult::SourceError;
	}

	DpFecResult result = WaitForStatus(kDpFecDecodeEnabledDetected,
		maxPolls, pollIntervalUs, DpFecResult::EnableTimeout);
	if (result != DpFecResult::Ok) {
		Rollback();
		return result;
	}
	fState = DpFecState::Enabled;
	return DpFecResult::Ok;
}


DpFecResult
DpFecController::Disable(uint32_t maxPolls, uint32_t pollIntervalUs)
{
	if (fState == DpFecState::NotReady)
		return DpFecResult::Ok;
	if (maxPolls == 0 || pollIntervalUs == 0)
		return DpFecResult::InvalidArgument;

	const bool wasEnabled = fState == DpFecState::Enabled;
	if (ClearStatusFlags() != DpFecResult::Ok)
		return DpFecResult::AuxError;

	if (wasEnabled && !fSource.SetSourceFecEnabled(false))
		return DpFecResult::SourceError;

	DpFecResult result = WriteSinkReady(false);
	if (result != DpFecResult::Ok)
		return result;
	if (!fSource.SetSourceFecReady(false))
		return DpFecResult::SourceError;

	fState = DpFecState::NotReady;
	if (!wasEnabled)
		return DpFecResult::Ok;

	return WaitForStatus(kDpFecDecodeDisabledDetected, maxPolls,
		pollIntervalUs, DpFecResult::DisableTimeout);
}

} // namespace amdgpu_rdna4
