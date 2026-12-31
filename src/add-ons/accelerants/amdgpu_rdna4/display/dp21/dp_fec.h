/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * DisplayPort FEC sink/source coordination.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP_FEC_H
#define HAIKU_AMDGPU_RDNA4_DP_FEC_H

#include "dp_aux.h"

#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint32_t kDpFecCapabilityAddress = 0x090;
static const uint32_t kDpFecConfigurationAddress = 0x120;
static const uint32_t kDpFecStatusAddress = 0x280;

static const uint8_t kDpFecCapable = 1 << 0;
static const uint8_t kDpFecReady = 1 << 0;
static const uint8_t kDpFecDecodeEnabledDetected = 1 << 0;
static const uint8_t kDpFecDecodeDisabledDetected = 1 << 1;

enum class DpFecState : uint8_t {
	NotReady,
	Ready,
	Enabled
};

enum class DpFecResult : uint8_t {
	Ok,
	InvalidArgument,
	NotSupported,
	AuxError,
	SourceError,
	EnableTimeout,
	DisableTimeout,
	InvalidStatus
};

class DpFecSourceOps {
public:
	virtual ~DpFecSourceOps() {}
	virtual bool SetSourceFecReady(bool ready) = 0;
	virtual bool SetSourceFecEnabled(bool enabled) = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

class DpFecController {
public:
	DpFecController(DpAuxChannel& aux, DpFecSourceOps& source);

	// Prepare before link training: advertise FEC_READY at the sink and
	// configure the source encoder's FEC-ready state.
	DpFecResult Prepare();

	// Call only after link training completes. Wait the DP-required 7 us
	// before enabling source FEC, then verify sink decode-enable detection.
	DpFecResult EnableAfterTraining(uint32_t maxPolls = 20,
		uint32_t pollIntervalUs = 10000);
	DpFecResult Disable(uint32_t maxPolls = 20,
		uint32_t pollIntervalUs = 10000);

	DpFecState State() const;

private:
	DpFecResult ReadStatus(uint8_t* status);
	DpFecResult WriteSinkReady(bool ready);
	DpFecResult ClearStatusFlags();
	DpFecResult WaitForStatus(uint8_t mask, uint32_t maxPolls,
		uint32_t pollIntervalUs, DpFecResult timeoutResult);
	void Rollback();

	DpAuxChannel& fAux;
	DpFecSourceOps& fSource;
	DpFecState fState;
};

} // namespace amdgpu_rdna4

#endif
