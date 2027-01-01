/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * UHBR link bring-up ordering: FEC ready, link training, then FEC enable.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_BRINGUP_H
#define HAIKU_AMDGPU_RDNA4_DP21_BRINGUP_H

#include "dp_fec.h"
#include "dp21_training.h"

namespace amdgpu_rdna4 {

enum class Dp21UhbrBringupStage : uint8_t {
	Complete,
	LinkConfig,
	FecPrepare,
	LinkTraining,
	FecEnable
};

struct Dp21UhbrBringupReport {
	Dp21UhbrBringupStage stage;
	DpFecResult fecResult;
	DpFecResult cleanupResult;
	Dp21UhbrTrainingResult trainingResult;
	Dp21UhbrOperationStatus linkConfigStatus;
	Dp21UhbrOperationStatus linkDisableStatus;
};

Dp21UhbrBringupReport BringUpDp21UhbrLink(DpFecController& fec,
	Dp21UhbrTrainingOps& trainingOps,
	const Dp21UhbrLinkConfig& linkConfig, uint8_t maxAttemptsPerPhase,
	uint32_t fecMaxPolls = 20, uint32_t fecPollIntervalUs = 10000);

} // namespace amdgpu_rdna4

#endif
