/*
 * Copyright 2026 Haiku RDNA4 driver contributors.
 * Distributed under the MIT license.
 */
#ifndef AMDGPU_RDNA4_PSP_TA_SESSION_H
#define AMDGPU_RDNA4_PSP_TA_SESSION_H

#include "psp_km_ring.h"

namespace amd::rdna4 {

struct PspV14TaCommandTransport {
	void* context;
	// Must submit the GPCOM command and wait for its fence before returning.
	// On success, the PSP response fields must be visible in command.
	uint32_t timeoutMs;
	bool (*submitAndWait)(void* context, PspV14GfxCommandBuffer* command,
		uint32_t timeoutMs);
};

enum class PspV14TaSessionStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidState,
	TransportError,
	PspCommandFailed,
	InvalidResponse
};

// Stateful TA session wrapper. It constructs commands and validates responses;
// actual GPU memory allocation, ring submission and fence handling are supplied
// by the transport and are not implemented here.
class PspV14TaSession {
public:
	PspV14TaSession();

	PspV14TaSessionStatus Load(uint64_t taGpuAddress, uint32_t taSize,
		uint64_t sharedBufferGpuAddress, uint32_t sharedBufferSize,
		const PspV14TaCommandTransport& transport);
	PspV14TaSessionStatus Invoke(uint32_t taCommandId,
		const PspV14TaCommandTransport& transport);
	PspV14TaSessionStatus Unload(
		const PspV14TaCommandTransport& transport);

	bool IsLoaded() const;
	uint32_t SessionId() const;

private:
	bool fLoaded;
	uint32_t fSessionId;
};

} // namespace amd::rdna4

#endif
