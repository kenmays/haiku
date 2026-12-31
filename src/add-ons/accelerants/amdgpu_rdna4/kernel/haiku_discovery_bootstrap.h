/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Reads the AMD early discovery bootstrap registers from the mapped BAR5.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_BOOTSTRAP_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_DISCOVERY_BOOTSTRAP_H

#include <KernelExport.h>
#include <SupportDefs.h>

#include "discovery_bootstrap.h"

namespace amdgpu_rdna4 {

class HaikuDiscoveryBootstrapReader {
public:
	HaikuDiscoveryBootstrapReader(volatile uint8_t* mmioBase,
		size_t mmioSize);

	status_t Read(DiscoveryBootstrapRegisters* registers) const;

private:
	status_t ReadRegisterIndex(uint32_t registerIndex,
		uint32_t* value) const;

	volatile uint8_t* fMmioBase;
	size_t fMmioSize;
};

} // namespace amdgpu_rdna4

#endif
