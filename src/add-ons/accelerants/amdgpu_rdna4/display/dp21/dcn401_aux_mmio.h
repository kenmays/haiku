/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Register-index-level DCN401 AUX engine implementation. The Haiku kernel
 * must still provide the verified register-index-to-MMIO translation.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_AUX_MMIO_H
#define HAIKU_AMDGPU_RDNA4_DCN401_AUX_MMIO_H

#include "dcn401_aux_backend.h"

namespace amdgpu_rdna4 {

struct Dcn401AuxRegisterMap {
	uint32_t baseIndex;
	uint32_t auxControl;
	uint32_t auxArbControl;
	uint32_t auxSwData;
	uint32_t auxSwControl;
	uint32_t auxInterruptControl;
	uint32_t auxSwStatus;
	uint32_t auxResetMask;
};

class Dcn401AuxRegisterIo {
public:
	virtual ~Dcn401AuxRegisterIo() {}
	virtual bool Lock() = 0;
	virtual void Unlock() = 0;
	virtual bool Read32(uint32_t baseIndex, uint32_t registerIndex,
		uint32_t* value) = 0;
	virtual bool Write32(uint32_t baseIndex, uint32_t registerIndex,
		uint32_t value) = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

// Verified AUX0 register indices from Linux DCN 4.1.0 generated headers.
// These are register indices, not byte offsets into the PCI BAR.
Dcn401AuxRegisterMap Dcn401Navi48Aux0RegisterMap();

class Dcn401AuxMmioHardware : public Dcn401AuxHardware {
public:
	Dcn401AuxMmioHardware(Dcn401AuxRegisterIo& io,
		const Dcn401AuxRegisterMap& registerMap,
		uint32_t pollLimit = 1000, uint32_t pollDelayUs = 10);

	Dcn401AuxIoStatus Submit(uint8_t request, uint32_t address,
		const uint8_t* txData, uint8_t size);
	// On Error, the caller must invoke AbortAndReset() to release ownership.
	Dcn401AuxPollStatus Poll(Dcn401AuxResult& result);
	void AbortAndReset();
	void DelayMicroseconds(uint32_t delay);

private:
	bool ReadRegister(uint32_t registerIndex, uint32_t* value);
	bool WriteRegister(uint32_t registerIndex, uint32_t value);
	bool UpdateField(uint32_t registerIndex, uint32_t mask,
		uint8_t shift, uint32_t value);
	bool WaitForField(uint32_t registerIndex, uint32_t mask,
		uint8_t shift, uint32_t expected);
	bool AcquireEngine();
	void ReleaseEngine();
	void ResetEngine();

	Dcn401AuxRegisterIo& fIo;
	Dcn401AuxRegisterMap fRegisters;
	uint32_t fPollLimit;
	uint32_t fPollDelayUs;
	uint8_t fSize;
	bool fActive;
	bool fOwnsEngine;
	bool fLocked;
};

} // namespace amdgpu_rdna4

#endif
