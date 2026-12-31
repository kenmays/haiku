/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Bounded HDMI FRL training coordinator. PHY operations are injected.
 */
#ifndef HAIKU_AMDGPU_RDNA4_FRL_TRAINING_H
#define HAIKU_AMDGPU_RDNA4_FRL_TRAINING_H

#include "scdc.h"

#include <stdint.h>

namespace amdgpu_rdna4 {

enum class FrlTrainingResult : uint8_t {
	Success,
	InvalidArgument,
	SinkNotSupported,
	SinkNotReady,
	UpdateTimeout,
	NeedsLowerRate,
	ScdcError,
	PhyError
};

class FrlTrainingPhyOps {
public:
	virtual ~FrlTrainingPhyOps() {}
	virtual bool SetTrainingPatterns(const uint8_t patterns[4]) = 0;
	virtual bool SetFfeLevel(uint8_t level) = 0;
	virtual void DisableTrainingPatterns() = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

FrlTrainingResult TrainHdmiFrlLink(ScdcChannel& scdc,
	FrlTrainingPhyOps& phy, ScdcFrlRate rate, uint8_t maxFfeLevel,
	uint32_t maxReadyPolls, uint32_t maxUpdatePolls,
	uint32_t pollIntervalUs);

} // namespace amdgpu_rdna4

#endif
