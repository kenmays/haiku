/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DCN401 AUX-engine transaction adapter. The register-level IO implementation
 * must be populated from the ASIC's generated register definitions.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_AUX_BACKEND_H
#define HAIKU_AMDGPU_RDNA4_DCN401_AUX_BACKEND_H

#include "../dp21/dp_aux.h"

namespace amdgpu_rdna4 {

enum class Dcn401AuxIoStatus : uint8_t {
	Ok,
	Busy,
	Error
};

enum class Dcn401AuxPollStatus : uint8_t {
	Pending,
	Complete,
	Error
};

struct Dcn401AuxResult {
	uint8_t reply;
	uint8_t transferred;
	uint8_t data[kDpAuxMaxPayload];
};

// This is the narrow register-IO seam. A concrete kernel implementation owns
// the DCN401 AUX register map, field masks, MMIO ordering and engine reset.
class Dcn401AuxHardware {
public:
	virtual ~Dcn401AuxHardware() {}
	virtual Dcn401AuxIoStatus Submit(uint8_t request, uint32_t address,
		const uint8_t* txData, uint8_t size) = 0;
	virtual Dcn401AuxPollStatus Poll(Dcn401AuxResult& result) = 0;
	virtual void AbortAndReset() = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

class Dcn401AuxBackend : public DpAuxBackend {
public:
	explicit Dcn401AuxBackend(Dcn401AuxHardware& hardware,
		uint32_t pollLimit = 1000, uint32_t pollDelayUs = 10);

	int32_t Transfer(DpAuxMessage& message);
	void DelayMicroseconds(uint32_t delay);

private:
	Dcn401AuxHardware& fHardware;
	uint32_t fPollLimit;
	uint32_t fPollDelayUs;
};

} // namespace amdgpu_rdna4

#endif
