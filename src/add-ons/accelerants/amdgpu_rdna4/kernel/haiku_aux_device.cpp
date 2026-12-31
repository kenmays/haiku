#include "haiku_aux_device.h"

#include <new>
#include <string.h>

namespace amdgpu_rdna4 {

HaikuDcn401AuxDevice::HaikuDcn401AuxDevice()
	:
	fMappedArea(-1),
	fMmioBase(nullptr),
	fPlatformOps(),
	fWindow(nullptr),
	fHardware(nullptr),
	fBackend(nullptr),
	fChannel(nullptr)
{
	memset(fDcnRegOffsets, 0, sizeof(fDcnRegOffsets));
}


HaikuDcn401AuxDevice::~HaikuDcn401AuxDevice()
{
	Shutdown();
}


status_t
HaikuDcn401AuxDevice::Initialize(const Dcn401RegisterBar& registerBar,
	uint8_t auxInstance, const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	if (IsInitialized())
		return B_BUSY;
	if (!fPlatformOps.IsValid())
		return B_NO_MEMORY;
	if (dcnRegOffsets == nullptr || offsetCount == 0
		|| offsetCount > kMaxRegisterOffsets) {
		return B_BAD_VALUE;
	}

	Dcn401AuxRegisterMap registerMap = {};
	if (!Dcn401Navi48AuxRegisterMap(auxInstance, &registerMap)
		|| registerMap.baseIndex >= offsetCount) {
		return B_BAD_VALUE;
	}

	memcpy(fDcnRegOffsets, dcnRegOffsets,
		offsetCount * sizeof(fDcnRegOffsets[0]));
	status_t status = MapDcn401RegisterBar(registerBar, &fMappedArea,
		&fMmioBase);
	if (status != B_OK)
		return status;

	fWindow = new(std::nothrow) Dcn401AuxMmioWindow(fMmioBase,
		(size_t)registerBar.size, fDcnRegOffsets, offsetCount, fPlatformOps);
	if (fWindow == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}

	fHardware = new(std::nothrow) Dcn401AuxMmioHardware(*fWindow,
		registerMap);
	if (fHardware == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}

	fBackend = new(std::nothrow) Dcn401AuxBackend(*fHardware);
	if (fBackend == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}

	fChannel = new(std::nothrow) DpAuxChannel(*fBackend);
	if (fChannel == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}
	return B_OK;
}


void
HaikuDcn401AuxDevice::Shutdown()
{
	// The owner must quiesce AUX callers before teardown. If a transfer left
	// the engine active, release software ownership before unmapping BAR5.
	if (fHardware != nullptr)
		fHardware->AbortAndReset();

	delete fChannel;
	fChannel = nullptr;
	delete fBackend;
	fBackend = nullptr;
	delete fHardware;
	fHardware = nullptr;
	delete fWindow;
	fWindow = nullptr;

	if (fMappedArea >= B_OK)
		UnmapDcn401RegisterBar(fMappedArea);
	fMappedArea = -1;
	fMmioBase = nullptr;
	memset(fDcnRegOffsets, 0, sizeof(fDcnRegOffsets));
}


DpAuxChannel*
HaikuDcn401AuxDevice::Channel() const
{
	return fChannel;
}


bool
HaikuDcn401AuxDevice::IsInitialized() const
{
	return fChannel != nullptr;
}

} // namespace amdgpu_rdna4
