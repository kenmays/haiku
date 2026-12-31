#include "dp21_bringup.h"

namespace amdgpu_rdna4 {

Dp21UhbrBringupReport
BringUpDp21UhbrLink(DpFecController& fec,
	Dp21UhbrTrainingOps& trainingOps, uint8_t laneCount,
	uint32_t channelEqDelayUs, uint8_t maxAttemptsPerPhase,
	uint32_t fecMaxPolls, uint32_t fecPollIntervalUs)
{
	Dp21UhbrBringupReport report = {
		Dp21UhbrBringupStage::Complete,
		DpFecResult::Ok,
		DpFecResult::Ok,
		Dp21UhbrTrainingResult::Success
	};

	report.fecResult = fec.Prepare();
	if (report.fecResult != DpFecResult::Ok) {
		report.stage = Dp21UhbrBringupStage::FecPrepare;
		return report;
	}

	report.trainingResult = TrainDp21UhbrLink(trainingOps, laneCount,
		channelEqDelayUs, maxAttemptsPerPhase);
	if (report.trainingResult != Dp21UhbrTrainingResult::Success) {
		report.stage = Dp21UhbrBringupStage::LinkTraining;
		report.cleanupResult = fec.Disable(fecMaxPolls,
			fecPollIntervalUs);
		return report;
	}

	report.fecResult = fec.EnableAfterTraining(fecMaxPolls,
		fecPollIntervalUs);
	if (report.fecResult != DpFecResult::Ok) {
		report.stage = Dp21UhbrBringupStage::FecEnable;
		report.cleanupResult = fec.Disable(fecMaxPolls,
			fecPollIntervalUs);
		return report;
	}

	return report;
}

} // namespace amdgpu_rdna4
