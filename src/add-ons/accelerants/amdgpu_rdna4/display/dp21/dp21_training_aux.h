/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DP AUX + source-PHY adapter for UHBR link training.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_TRAINING_AUX_H
#define HAIKU_AMDGPU_RDNA4_DP21_TRAINING_AUX_H

#include "dp_aux.h"
#include "dp21_training.h"

namespace amdgpu_rdna4 {

static const uint32_t kDpTrainingPatternSetAddress = 0x102;
static const uint32_t kDpTrainingLane0SetAddress = 0x103;
static const uint32_t kDpLinkStatusAddress = 0x202;
static const uint32_t kDpTrainingAuxReadIntervalAddress = 0x2216;
static const uint32_t kDpSinkStatusAddress = 0x205;
static const uint8_t kDpIntraHopAuxReplyIndication = 1 << 3;

class Dp21UhbrSourcePhyOps {
public:
	virtual ~Dp21UhbrSourcePhyOps() {}
	virtual bool ConfigureLink(const Dp21UhbrLinkConfig& config) = 0;
	virtual bool DisableLink() = 0;
	virtual bool SetTrainingPattern(Dp21UhbrTrainingPattern pattern) = 0;
	virtual bool IsLaneFfePresetSupported(uint8_t lane,
		uint8_t preset) const = 0;
	virtual bool SetLaneFfePresets(
		const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount) = 0;
};

class Dp21UhbrAuxTrainingOps : public Dp21UhbrTrainingOps {
public:
	Dp21UhbrAuxTrainingOps(DpAuxChannel& aux, Dp21UhbrSourcePhyOps& source);

	Dp21UhbrOperationStatus ConfigureLink(
		const Dp21UhbrLinkConfig& config);
	Dp21UhbrOperationStatus DisableLink();
	Dp21UhbrOperationStatus SetPattern(
		Dp21UhbrTrainingPattern pattern);
	bool IsLaneFfePresetSupported(uint8_t lane, uint8_t preset) const;
	Dp21UhbrOperationStatus SetLaneFfePresets(
		const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount);
	Dp21UhbrOperationStatus ReadLinkStatus(
		uint8_t status[kDp21LinkStatusSize]);
	Dp21UhbrOperationStatus ReadTrainingAuxIntervalUs(uint32_t* delayUs);
	Dp21UhbrOperationStatus WaitForIntraHopClear(uint32_t pollIntervalUs,
		uint32_t timeoutUs);
	void DelayMicroseconds(uint32_t delay);

private:
	DpAuxChannel& fAux;
	Dp21UhbrSourcePhyOps& fSource;
};

} // namespace amdgpu_rdna4

#endif
