/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * UHBR link bring-up ordering: FEC ready, link training, then FEC enable.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_BRINGUP_H
#define HAIKU_AMDGPU_RDNA4_DP21_BRINGUP_H

#include "dp_fec.h"
#include "dp21_caps_aux.h"
#include "dp21_training.h"

namespace amdgpu_rdna4 {

enum class Dp21UhbrBringupStage : uint8_t {
	Complete,
	CapabilityRead,
	LinkSelection,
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
	Dp21CapabilityReadStatus capabilityStatus;
	Dp21LinkStatus linkSelectionStatus;
	Dp21UhbrOperationStatus linkConfigStatus;
	Dp21UhbrOperationStatus linkDisableStatus;
};

Dp21UhbrBringupReport BringUpDp21UhbrLinkFromAux(
	DpAuxChannel& aux, uint8_t sourceRates, uint8_t sourceLaneCount,
	uint8_t sinkLaneCount, uint64_t requiredPayloadBps,
	bool enhancedFraming, bool downspread, DpFecController& fec,
	Dp21UhbrTrainingOps& trainingOps, uint8_t maxAttemptsPerPhase,
	uint32_t fecMaxPolls = 100, uint32_t fecPollIntervalUs = 1000);

Dp21UhbrBringupReport BringUpDp21UhbrLink(DpFecController& fec,
	Dp21UhbrTrainingOps& trainingOps,
	const Dp21UhbrLinkConfig& linkConfig, uint8_t maxAttemptsPerPhase,
	uint32_t fecMaxPolls = 20, uint32_t fecPollIntervalUs = 10000);

} // namespace amdgpu_rdna4

#endif
