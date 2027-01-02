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

// Register values below are taken from the pinned DCN 4.1.0 generated
// register headers. Indices are dword register indices in base segment 2.
bool Dcn401Navi48HpoDpPatternRegisterMaps(
	Dcn401HpoDpPatternRegisterMap maps[4]);

struct Dcn401HpoDpControlRegisterMap {
	uint32_t baseIndex;
	uint32_t clockControlRegister;
	uint32_t clockEnableMask;
	uint32_t controlRegister;
	uint32_t statusRegister;
	uint32_t statusMask;
	uint32_t dphyResetMask;
	uint32_t dphyEnableMask;
	uint32_t precoderEnableMask;
	uint32_t laneCountMask;
	uint8_t laneCountShift;
};

bool Dcn401Navi48HpoDpControlRegisterMaps(
	Dcn401HpoDpControlRegisterMap maps[4]);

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

class Dcn401HpoDpLinkControlWriter {
public:
	Dcn401HpoDpLinkControlWriter(Dcn401AuxRegisterIo& io,
		const Dcn401HpoDpControlRegisterMap maps[4]);

	bool IsValid(uint8_t hpoEncoderInstance) const;
	bool Enable(uint8_t hpoEncoderInstance, uint8_t laneCount);
	bool Disable(uint8_t hpoEncoderInstance);

private:
	bool UpdateField(const Dcn401HpoDpControlRegisterMap& map,
		uint32_t registerIndex, uint32_t mask, uint32_t value);

	Dcn401AuxRegisterIo& fIo;
	Dcn401HpoDpControlRegisterMap fMaps[4];
};

class Dcn401AtomBiosTransmitterControlExecutor {
public:
	virtual ~Dcn401AtomBiosTransmitterControlExecutor() {}
	virtual bool IsFfePresetSupported(uint8_t preset) const = 0;
	virtual bool Execute(const Dcn401AtomBiosTransmitterControlRequest& request) = 0;
};

class Dcn401AtomBiosV17CommandTableRunner {
public:
	virtual ~Dcn401AtomBiosV17CommandTableRunner() {}
	// Synchronously consumes/copies the parameter block and executes the
	// ATOM command table at the supplied VBIOS-relative offset.
	virtual bool ExecuteCommandTable(uint16_t commandTableOffset,
		const void* parameters, uint16_t parameterSize) = 0;
};

class Dcn401AtomBiosV17TransmitterControlExecutor
	: public Dcn401AtomBiosTransmitterControlExecutor {
public:
	Dcn401AtomBiosV17TransmitterControlExecutor(
		Dcn401AtomBiosV17CommandTableRunner& runner,
		uint16_t commandTableOffset, uint8_t maxFfePreset);
	bool Execute(const Dcn401AtomBiosTransmitterControlRequest& request);
	bool IsFfePresetSupported(uint8_t preset) const;

private:
	Dcn401AtomBiosV17CommandTableRunner& fRunner;
	uint16_t fCommandTableOffset;
	uint8_t fMaxFfePreset;
};

class Dcn401HpoDpPhyBackendImpl : public Dcn401HpoDpPhyBackend {
public:
	Dcn401HpoDpPhyBackendImpl(Dcn401HpoDpPatternWriter& patternWriter,
		Dcn401HpoDpLinkControlWriter& linkControlWriter,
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
	Dcn401HpoDpLinkControlWriter& fLinkControlWriter;
	Dcn401AtomBiosTransmitterControlExecutor& fBiosExecutor;
};

} // namespace amdgpu_rdna4

#endif
