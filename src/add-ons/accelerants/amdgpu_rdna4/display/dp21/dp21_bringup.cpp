#include "dp21_bringup.h"

namespace amdgpu_rdna4 {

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
