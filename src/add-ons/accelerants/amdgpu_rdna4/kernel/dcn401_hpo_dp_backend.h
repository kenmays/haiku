/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DCN401 HPO DP pattern register writer and ATOMBIOS FFE backend adapter.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_HPO_DP_BACKEND_H
#define HAIKU_AMDGPU_RDNA4_DCN401_HPO_DP_BACKEND_H

#include "dcn401_hpo_dp_phy.h"
#include "../display/dp21/dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

struct Dcn401HpoDpPatternRegisterMap {
	uint32_t baseIndex;
	uint32_t controlRegister;
	uint32_t modeMask;
	uint8_t modeShift;
	uint8_t modeLinkActive;
	uint8_t modeTps1;
	uint8_t modeTps2;
};

class Dcn401HpoDpPatternWriter {
public:
	Dcn401HpoDpPatternWriter(Dcn401AuxRegisterIo& io,
		const Dcn401HpoDpPatternRegisterMap maps[4]);

	bool IsValid(uint8_t hpoEncoderInstance) const;
	bool SetPattern(uint8_t hpoEncoderInstance,
		Dp21UhbrTrainingPattern pattern);

private:
	Dcn401AuxRegisterIo& fIo;
	Dcn401HpoDpPatternRegisterMap fMaps[4];
};

class Dcn401AtomBiosTransmitterControlExecutor {
public:
	virtual ~Dcn401AtomBiosTransmitterControlExecutor() {}
	virtual bool IsFfePresetSupported(uint8_t preset) const = 0;
	virtual bool Execute(const Dcn401AtomBiosTransmitterControlRequest& request) = 0;
};

class Dcn401HpoDpPhyBackendImpl : public Dcn401HpoDpPhyBackend {
public:
	Dcn401HpoDpPhyBackendImpl(Dcn401HpoDpPatternWriter& patternWriter,
		Dcn401AtomBiosTransmitterControlExecutor& biosExecutor);

	bool EnableHpoDpOutput(const Dcn401HpoDpPhyContext& context,
		const Dp21UhbrLinkConfig& config);
	bool DisableHpoDpOutput(const Dcn401HpoDpPhyContext& context);
	bool SetHpoTrainingPattern(uint8_t hpoEncoderInstance,
		Dp21UhbrTrainingPattern pattern);
	bool IsFfePresetSupported(uint8_t preset) const;
	bool ExecuteTransmitterControl(const Dcn401AtomBiosTransmitterControlRequest& request);

private:
	Dcn401HpoDpPatternWriter& fPatternWriter;
	Dcn401AtomBiosTransmitterControlExecutor& fBiosExecutor;
};

} // namespace amdgpu_rdna4

#endif
