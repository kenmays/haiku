/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#include "psp_ta_session.h"

namespace amd::rdna4 {

PspV14TaSession::PspV14TaSession()
	:
	fLoaded(false),
	fSessionId(0)
{
}


PspV14TaSessionStatus
PspV14TaSession::Load(uint64_t taGpuAddress, uint32_t taSize,
	uint64_t sharedBufferGpuAddress, uint32_t sharedBufferSize,
	const PspV14TaCommandTransport& transport)
{
	if (fLoaded)
		return PspV14TaSessionStatus::InvalidState;
	if (transport.submitAndWait == nullptr || transport.timeoutMs == 0)
		return PspV14TaSessionStatus::InvalidArgument;

	PspV14GfxCommandBuffer command{};
	if (BuildPspV14LoadTaCommand(taGpuAddress, taSize,
			sharedBufferGpuAddress, sharedBufferSize, false, &command)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidArgument;
	}
	if (!transport.submitAndWait(transport.context, &command, transport.timeoutMs))
		return PspV14TaSessionStatus::TransportError;

	uint32_t responseStatus = 0;
	uint32_t sessionId = 0;
	if (ReadPspV14GfxResponse(&command, &responseStatus, &sessionId)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidResponse;
	}
	if (responseStatus != 0)
		return PspV14TaSessionStatus::PspCommandFailed;
	if (sessionId == 0)
		return PspV14TaSessionStatus::InvalidResponse;

	fSessionId = sessionId;
	fLoaded = true;
	return PspV14TaSessionStatus::Ok;
}


PspV14TaSessionStatus
PspV14TaSession::Invoke(uint32_t taCommandId,
	const PspV14TaCommandTransport& transport)
{
	if (!fLoaded)
		return PspV14TaSessionStatus::InvalidState;
	if (transport.submitAndWait == nullptr || transport.timeoutMs == 0)
		return PspV14TaSessionStatus::InvalidArgument;

	PspV14GfxCommandBuffer command{};
	if (BuildPspV14InvokeCommand(fSessionId, taCommandId, &command)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidArgument;
	}
	if (!transport.submitAndWait(transport.context, &command, transport.timeoutMs))
		return PspV14TaSessionStatus::TransportError;

	uint32_t responseStatus = 0;
	uint32_t responseSession = 0;
	if (ReadPspV14GfxResponse(&command, &responseStatus, &responseSession)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidResponse;
	}
	(void)responseSession;
	return responseStatus == 0 ? PspV14TaSessionStatus::Ok
		: PspV14TaSessionStatus::PspCommandFailed;
}


PspV14TaSessionStatus
PspV14TaSession::Unload(const PspV14TaCommandTransport& transport)
{
	if (!fLoaded)
		return PspV14TaSessionStatus::InvalidState;
	if (transport.submitAndWait == nullptr || transport.timeoutMs == 0)
		return PspV14TaSessionStatus::InvalidArgument;

	PspV14GfxCommandBuffer command{};
	if (BuildPspV14UnloadTaCommand(fSessionId, &command)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidArgument;
	}
	if (!transport.submitAndWait(transport.context, &command, transport.timeoutMs))
		return PspV14TaSessionStatus::TransportError;

	uint32_t responseStatus = 0;
	uint32_t responseSession = 0;
	if (ReadPspV14GfxResponse(&command, &responseStatus, &responseSession)
		!= PspV14KmRingStatus::Ok) {
		return PspV14TaSessionStatus::InvalidResponse;
	}
	(void)responseSession;
	if (responseStatus != 0)
		return PspV14TaSessionStatus::PspCommandFailed;

	fLoaded = false;
	fSessionId = 0;
	return PspV14TaSessionStatus::Ok;
}


bool
PspV14TaSession::IsLoaded() const
{
	return fLoaded;
}


uint32_t
PspV14TaSession::SessionId() const
{
	return fSessionId;
}

} // namespace amd::rdna4
