#include "dp21_bringup.h"

namespace amdgpu_rdna4 {

Dp21UhbrBringupReport
BringUpDp21UhbrLinkFromAux(DpAuxChannel& aux, uint8_t sourceRates,
	uint8_t sourceLaneCount, uint8_t sinkLaneCount,
	uint64_t requiredPayloadBps, bool enhancedFraming, bool downspread,
	DpFecController& fec, Dp21UhbrTrainingOps& trainingOps,
	uint8_t maxAttemptsPerPhase, uint32_t fecMaxPolls,
	uint32_t fecPollIntervalUs)
{
	Dp21UhbrBringupReport report = {
		Dp21UhbrBringupStage::CapabilityRead,
		DpFecResult::Ok,
		DpFecResult::Ok,
		Dp21UhbrTrainingResult::CapabilityUnsupported,
		Dp21CapabilityReadStatus::InvalidArgument,
		Dp21LinkStatus::InvalidArgument,
		Dp21UhbrOperationStatus::Ok,
		Dp21UhbrOperationStatus::Ok
	};

	Dp21Capabilities capabilities = {};
	report.capabilityStatus = ReadDp21Capabilities(aux, sourceRates,
		&capabilities);
	if (report.capabilityStatus != Dp21CapabilityReadStatus::Ok) {
		report.trainingResult = report.capabilityStatus
			== Dp21CapabilityReadStatus::AuxError
			? Dp21UhbrTrainingResult::AuxError
			: Dp21UhbrTrainingResult::CapabilityUnsupported;
		return report;
	}

	Dp21UhbrLinkConfig linkConfig = {};
	report.linkSelectionStatus = SelectDp21UhbrLinkConfig(capabilities,
		sourceLaneCount, sinkLaneCount, requiredPayloadBps,
		enhancedFraming, downspread, &linkConfig);
	if (report.linkSelectionStatus != Dp21LinkStatus::Ok) {
		report.stage = Dp21UhbrBringupStage::LinkSelection;
		report.trainingResult = Dp21UhbrTrainingResult::LinkSelectionFailed;
		return report;
	}

	report = BringUpDp21UhbrLink(fec, trainingOps, linkConfig,
		maxAttemptsPerPhase, fecMaxPolls, fecPollIntervalUs);
	report.capabilityStatus = Dp21CapabilityReadStatus::Ok;
	report.linkSelectionStatus = Dp21LinkStatus::Ok;
	return report;
}


Dp21UhbrBringupReport
BringUpDp21UhbrLink(DpFecController& fec,
	Dp21UhbrTrainingOps& trainingOps,
	const Dp21UhbrLinkConfig& linkConfig, uint8_t maxAttemptsPerPhase,
	uint32_t fecMaxPolls, uint32_t fecPollIntervalUs)
{
	Dp21UhbrBringupReport report = {
		Dp21UhbrBringupStage::Complete,
		DpFecResult::Ok,
		DpFecResult::Ok,
		Dp21UhbrTrainingResult::Success,
		Dp21CapabilityReadStatus::Ok,
		Dp21LinkStatus::Ok,
		Dp21UhbrOperationStatus::Ok,
		Dp21UhbrOperationStatus::Ok
	};

	report.linkConfigStatus = trainingOps.ConfigureLink(linkConfig);
	if (report.linkConfigStatus != Dp21UhbrOperationStatus::Ok) {
		report.stage = Dp21UhbrBringupStage::LinkConfig;
		report.trainingResult = report.linkConfigStatus
			== Dp21UhbrOperationStatus::AuxError
			? Dp21UhbrTrainingResult::AuxError
			: Dp21UhbrTrainingResult::PhyError;
		report.linkDisableStatus = trainingOps.DisableLink();
		return report;
	}

	report.fecResult = fec.Prepare();
	if (report.fecResult != DpFecResult::Ok) {
		report.stage = Dp21UhbrBringupStage::FecPrepare;
		report.cleanupResult = fec.Disable(fecMaxPolls,
			fecPollIntervalUs);
		report.linkDisableStatus = trainingOps.DisableLink();
		return report;
	}

	report.trainingResult = TrainDp21UhbrLink(trainingOps,
		linkConfig.laneCount, maxAttemptsPerPhase);
	if (report.trainingResult != Dp21UhbrTrainingResult::Success) {
		report.stage = Dp21UhbrBringupStage::LinkTraining;
		report.cleanupResult = fec.Disable(fecMaxPolls,
			fecPollIntervalUs);
		report.linkDisableStatus = trainingOps.DisableLink();
		return report;
	}

	report.fecResult = fec.EnableAfterTraining(fecMaxPolls,
		fecPollIntervalUs);
	if (report.fecResult != DpFecResult::Ok) {
		report.stage = Dp21UhbrBringupStage::FecEnable;
		report.cleanupResult = fec.Disable(fecMaxPolls,
			fecPollIntervalUs);
		report.linkDisableStatus = trainingOps.DisableLink();
		return report;
	}

	return report;
}

} // namespace amdgpu_rdna4
