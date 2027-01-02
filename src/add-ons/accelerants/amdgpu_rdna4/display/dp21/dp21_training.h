/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DisplayPort UHBR 128b/132b link-training status helpers.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP21_TRAINING_H
#define HAIKU_AMDGPU_RDNA4_DP21_TRAINING_H

#include <stdint.h>

#include "dp21_link_config.h"

namespace amdgpu_rdna4 {

static const uint8_t kDp21LaneCountMax = 4;
static const uint8_t kDp21LinkStatusSize = 6;

struct Dp21TrainingStatus {
	bool linkTrainingFailed;
	bool eqInterlaneAlignDone;
	bool cdsInterlaneAlignDone;
	bool laneSymbolLocked[kDp21LaneCountMax];
	bool laneChannelEqDone[kDp21LaneCountMax];
	uint8_t requestedFfePreset[kDp21LaneCountMax];
};

enum class Dp21UhbrTrainingPattern : uint8_t {
	Disabled,
	Tps1,
	Tps2,
	Tps2Cds
};

enum class Dp21UhbrOperationStatus : uint8_t {
	Ok,
	AuxError,
	PhyError,
	Timeout
};

enum class Dp21UhbrTrainingResult : uint8_t {
	Success,
	InvalidArgument,
	CapabilityUnsupported,
	LinkSelectionFailed,
	AuxError,
	PhyError,
	SinkReportedFailure,
	ClockRecoveryFailed,
	ChannelEqualizationFailed,
	CdsFailed,
	FfePresetUnsupported,
	TrainingTimeout,
	IntraHopTimeout
};

class Dp21UhbrTrainingOps {
public:
	virtual ~Dp21UhbrTrainingOps() {}
	virtual Dp21UhbrOperationStatus ConfigureLink(
		const Dp21UhbrLinkConfig& config) = 0;
	virtual Dp21UhbrOperationStatus DisableLink() = 0;
	virtual Dp21UhbrOperationStatus SetPattern(
		Dp21UhbrTrainingPattern pattern) = 0;
	virtual bool IsLaneFfePresetSupported(uint8_t lane, uint8_t preset) const = 0;
	virtual Dp21UhbrOperationStatus SetLaneFfePresets(
		const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount) = 0;
	virtual Dp21UhbrOperationStatus ReadLinkStatus(
		uint8_t status[kDp21LinkStatusSize]) = 0;
	virtual Dp21UhbrOperationStatus ReadTrainingAuxIntervalUs(
		uint32_t* delayUs) = 0;
	virtual Dp21UhbrOperationStatus WaitForIntraHopClear(
		uint32_t pollIntervalUs, uint32_t timeoutUs) = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

Dp21UhbrTrainingResult TrainDp21UhbrLink(Dp21UhbrTrainingOps& ops,
	uint8_t laneCount, uint8_t maxAttemptsPerPhase);

enum class Dp21TrainingStatusCode : uint8_t {
	Ok,
	InvalidArgument,
	LinkTrainingFailed
};

// linkStatus is the six-byte DPCD status window beginning at 0x202.
// FFE requests are decoded from the two lane-adjust request bytes.
Dp21TrainingStatusCode DecodeDp21TrainingStatus(const uint8_t* linkStatus,
	uint8_t laneCount, Dp21TrainingStatus* status);

bool IsDp21UhbrClockRecoveryComplete(const Dp21TrainingStatus& status,
	uint8_t laneCount);
bool IsDp21UhbrChannelEqualizationComplete(const Dp21TrainingStatus& status,
	uint8_t laneCount);
bool IsDp21UhbrInterlaneAlignComplete(const Dp21TrainingStatus& status);
bool IsDp21UhbrCdsComplete(const Dp21TrainingStatus& status,
	uint8_t laneCount);

// Generic DPCD 0x2216 AUX interval reader: (low7 + 1) * 1ms when
// bit 7 is set, otherwise (low7 + 1) * 2ms. Raw 0x00 is 2ms.
uint32_t DecodeDp21TrainingAuxIntervalUs(uint8_t dpcdValue);

// Separate DPRX UHBR channel-EQ delay decoder. The low-seven-bit code maps
// 0..6 to 400us, 4/8/12/16/32/64ms. Unknown codes fail closed.
bool DecodeDp21ChannelEqDelayUs(uint8_t dpcdValue, uint32_t* delayUs);

} // namespace amdgpu_rdna4

#endif
