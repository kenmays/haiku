/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Composes the Haiku BAR mapping, DCN401 AUX MMIO engine and DP AUX protocol.
 */
#ifndef HAIKU_AMDGPU_RDNA4_HAIKU_AUX_DEVICE_H
#define HAIKU_AMDGPU_RDNA4_HAIKU_AUX_DEVICE_H

#include "haiku_mmio_platform.h"
#include "dcn401_aux_backend.h"
#include "dp_aux.h"

namespace amdgpu_rdna4 {

class HaikuDcn401AuxDevice {
public:
	HaikuDcn401AuxDevice();
	~HaikuDcn401AuxDevice();

	status_t Initialize(const Dcn401RegisterBar& registerBar,
		uint8_t auxInstance, const uint32_t* dcnRegOffsets,
		size_t offsetCount);
	status_t InitializeMapped(volatile uint8_t* mmioBase, size_t mmioSize,
		uint8_t auxInstance, const uint32_t* dcnRegOffsets,
		size_t offsetCount);
	status_t Shutdown();

	DpAuxChannel* Channel() const;
	// Borrowed shared MMIO register interface; valid only until Shutdown().
	Dcn401AuxRegisterIo* RegisterIo() const;
	bool IsInitialized() const;
	// Includes a retained BAR mapping after a failed delete_area().
	bool HasPendingCleanup() const;

private:
	HaikuDcn401AuxDevice(const HaikuDcn401AuxDevice&);
	HaikuDcn401AuxDevice& operator=(const HaikuDcn401AuxDevice&);

	status_t InitializeWithBase(volatile uint8_t* mmioBase, size_t mmioSize,
		area_id mappedArea, bool ownsMapping, uint8_t auxInstance,
		const uint32_t* dcnRegOffsets, size_t offsetCount);

	static const size_t kMaxRegisterOffsets = 16;

	area_id fMappedArea;
	volatile uint8_t* fMmioBase;
	bool fOwnsMapping;
	uint32_t fDcnRegOffsets[kMaxRegisterOffsets];
	HaikuDcn401AuxMmioPlatformOps fPlatformOps;
	Dcn401AuxMmioWindow* fWindow;
	Dcn401AuxMmioHardware* fHardware;
	Dcn401AuxBackend* fBackend;
	DpAuxChannel* fChannel;
};

} // namespace amdgpu_rdna4

#endif
