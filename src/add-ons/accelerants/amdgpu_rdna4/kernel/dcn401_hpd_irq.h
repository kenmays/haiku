/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DCN401 HPD interrupt register mapping and acknowledge/rearm operations.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_HPD_IRQ_H
#define HAIKU_AMDGPU_RDNA4_DCN401_HPD_IRQ_H

#include <stdint.h>

#include "../display/dp21/dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

struct Dcn401HpdInterruptMap {
	uint32_t baseIndex;
	uint32_t statusRegister;
	uint32_t controlRegister;
	uint32_t filterRegister;
	uint32_t senseDelayedMask;
	uint32_t interruptEnableMask;
	uint32_t interruptAckMask;
	uint32_t interruptPolarityMask;
	uint32_t connectDelayMask;
	uint8_t connectDelayShift;
	uint32_t disconnectDelayMask;
	uint8_t disconnectDelayShift;
	uint8_t hpdSource;
};

enum class Dcn401HpdIrqStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidSource,
	Busy,
	RegisterIoError
};

bool BuildDcn401HpdInterruptMap(uint8_t hpdSource,
	Dcn401HpdInterruptMap* map);

class Dcn401HpdInterruptController {
public:
	Dcn401HpdInterruptController(Dcn401AuxRegisterIo& io,
		const Dcn401HpdInterruptMap& map);

	bool IsValid() const;
	Dcn401HpdIrqStatus SetEnabled(bool enabled);
	Dcn401HpdIrqStatus ReadSenseDelayed(bool* connected);
	Dcn401HpdIrqStatus AcknowledgeAndRearm(bool* connected);
	Dcn401HpdIrqStatus SetFilterCounts(uint8_t connectDelay,
		uint8_t disconnectDelay);

private:
	bool Read(uint32_t registerIndex, uint32_t* value);
	bool Write(uint32_t registerIndex, uint32_t value);
	bool UpdateField(uint32_t registerIndex, uint32_t mask,
		uint8_t shift, uint32_t value);

	Dcn401AuxRegisterIo& fIo;
	Dcn401HpdInterruptMap fMap;
};

class Dcn401HpdPollingService {
public:
	explicit Dcn401HpdPollingService(
		Dcn401HpdInterruptController& controller);
	Dcn401HpdIrqStatus Poll(bool* changed, bool* connected);
	void Reset();

private:
	Dcn401HpdInterruptController& fController;
	bool fHasSample;
	bool fLastConnected;
};

} // namespace amdgpu_rdna4

#endif
