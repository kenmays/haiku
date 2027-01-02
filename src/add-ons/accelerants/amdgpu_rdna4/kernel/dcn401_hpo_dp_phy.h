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

// Values from enum engine_id in the pinned AMD Display Core reference.
static const uint8_t kDcn401HpoDpEngineIdBase = 12;
static const uint8_t kDcn401HpoDpEngineCount = 4;

struct Dcn401HpoDpPhyContext {
	uint8_t hpoEncoderInstance;
	uint8_t hpoEngineId;
	uint16_t connectorObjectId;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t hpdSource;
	uint8_t laneCount;
	uint32_t pixelClockKHz;
};

bool BuildDcn401HpoDpPhyContext(const Dcn401ConnectorRoute& route,
	uint8_t hpoEncoderInstance, uint8_t hpoEngineId,
	const Dp21UhbrLinkConfig& config, Dcn401HpoDpPhyContext* context);

enum class Dcn401AtomBiosTransmitterAction : uint8_t {
	EnableOutput,
	DisableOutput,
	SetVoltageAndPreemphasis
};

enum class Dcn401AtomBiosSignal : uint8_t {
	DisplayPortMst
};

struct Dcn401AtomBiosTransmitterControlRequest {
	Dcn401AtomBiosTransmitterAction action;
	Dcn401AtomBiosSignal signal;
	uint16_t connectorObjectId;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	uint8_t hpdSource;
	uint8_t hpoEngineId;
	uint8_t laneCount;
	uint32_t pixelClockKHz;
	uint8_t ffePreset;
};

// Byte layout of the v1.7 DIG1_TRANSMITTER_CONTROL payload used by
// AMD Display Core. Natural layout is 60 bytes (the 32-bit symbol clock
// begins at offset 4); reserved bytes must be zero.
struct Dcn401AtomBiosTransmitterControlV17Payload {
	uint8_t phyId;
	uint8_t action;
	uint8_t modeLaneSet;
	uint8_t laneCount;
	uint32_t symbolClock10Khz;
	uint8_t hpdSelect;
	uint8_t digFrontEndSelect;
	uint8_t connectorObjectId;
	uint8_t hpoInstance;
	uint8_t reserved1;
	uint8_t skipPhySscReduction;
	uint8_t reserved2[2];
	uint32_t reserved3[11];
};

static_assert(sizeof(Dcn401AtomBiosTransmitterControlV17Payload) == 60,
	"ATOMBIOS v1.7 transmitter-control payload size mismatch");

bool BuildDcn401AtomBiosV17TransmitterControlPayload(
	const Dcn401AtomBiosTransmitterControlRequest& request,
	Dcn401AtomBiosTransmitterControlV17Payload* payload);

bool BuildDcn401AtomBiosTransmitterControlRequest(const Dcn401HpoDpPhyContext& context,
	uint8_t preset, Dcn401AtomBiosTransmitterControlRequest* request);
bool BuildDcn401AtomBiosOutputRequest(const Dcn401HpoDpPhyContext& context,
	Dcn401AtomBiosTransmitterAction action,
	Dcn401AtomBiosTransmitterControlRequest* request);

class Dcn401HpoDpPhyBackend {
public:
	virtual ~Dcn401HpoDpPhyBackend() {}
	virtual bool EnableHpoDpOutput(const Dcn401HpoDpPhyContext& context,
		const Dp21UhbrLinkConfig& config) = 0;
	virtual bool DisableHpoDpOutput(const Dcn401HpoDpPhyContext& context) = 0;
	virtual bool SetHpoTrainingPattern(uint8_t hpoEncoderInstance,
		Dp21UhbrTrainingPattern pattern) = 0;
	virtual bool IsFfePresetSupported(uint8_t preset) const = 0;
	// The command executor maps transmitterIndex to ATOM PHY ID, carries the
	// connector object ID in connobj_id, and executes TRANSMITTER_CONTROL.
	virtual bool ExecuteTransmitterControl(
		const Dcn401AtomBiosTransmitterControlRequest& request) = 0;
};

class Dcn401HpoDpSourcePhyOps : public Dp21UhbrSourcePhyOps {
public:
	Dcn401HpoDpSourcePhyOps(Dcn401HpoDpPhyBackend& backend,
		const Dcn401HpoDpPhyContext& context);

	bool IsValid() const;
	bool ConfigureLink(const Dp21UhbrLinkConfig& config);
	bool DisableLink();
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
