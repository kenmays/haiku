/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DCN401 HPO DP source-PHY policy adapter.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_HPO_DP_PHY_H
#define HAIKU_AMDGPU_RDNA4_DCN401_HPO_DP_PHY_H

#include "../display/dp21/dp21_training_aux.h"
#include "atombios_topology.h"

namespace amdgpu_rdna4 {

struct Dcn401HpoDpPhyContext {
	uint8_t hpoEncoderInstance;
	uint8_t hpoEngineId;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t hpdSource;
	uint8_t laneCount;
	uint32_t pixelClockKHz;
};

bool BuildDcn401HpoDpPhyContext(const Dcn401ConnectorRoute& route,
	uint8_t hpoEncoderInstance, uint8_t hpoEngineId, uint8_t laneCount,
	uint32_t pixelClockKHz, Dcn401HpoDpPhyContext* context);

enum class Dcn401AtomBiosTransmitterAction : uint8_t {
	SetVoltageAndPreemphasis
};

enum class Dcn401AtomBiosSignal : uint8_t {
	DisplayPortMst
};

struct Dcn401AtomBiosFfeRequest {
	Dcn401AtomBiosTransmitterAction action;
	Dcn401AtomBiosSignal signal;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t hpdSource;
	uint8_t hpoEngineId;
	uint8_t laneCount;
	uint32_t pixelClockKHz;
	uint8_t ffePreset;
};

bool BuildDcn401AtomBiosFfeRequest(const Dcn401HpoDpPhyContext& context,
	uint8_t preset, Dcn401AtomBiosFfeRequest* request);

class Dcn401HpoDpPhyBackend {
public:
	virtual ~Dcn401HpoDpPhyBackend() {}
	virtual bool SetHpoTrainingPattern(uint8_t hpoEncoderInstance,
		Dp21UhbrTrainingPattern pattern) = 0;
	virtual bool IsFfePresetSupported(uint8_t preset) const = 0;
	// The command executor maps encoderObjectId to ATOM transmitter ID and
	// executes TRANSMITTER_CONTROL_SET_VOLTAGE_AND_PREEMPASIS.
	virtual bool ExecuteTransmitterControl(
		const Dcn401AtomBiosFfeRequest& request) = 0;
};

class Dcn401HpoDpSourcePhyOps : public Dp21UhbrSourcePhyOps {
public:
	Dcn401HpoDpSourcePhyOps(Dcn401HpoDpPhyBackend& backend,
		const Dcn401HpoDpPhyContext& context);

	bool IsValid() const;
	bool SetTrainingPattern(Dp21UhbrTrainingPattern pattern);
	bool IsLaneFfePresetSupported(uint8_t lane, uint8_t preset) const;
	bool SetLaneFfePresets(
		const uint8_t presets[kDp21LaneCountMax], uint8_t laneCount);

private:
	Dcn401HpoDpPhyBackend& fBackend;
	Dcn401HpoDpPhyContext fContext;
};

} // namespace amdgpu_rdna4

#endif
