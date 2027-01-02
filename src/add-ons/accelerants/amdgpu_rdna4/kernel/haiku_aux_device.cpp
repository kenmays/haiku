#include "haiku_aux_device.h"

#include <new>
#include <string.h>

namespace amdgpu_rdna4 {

HaikuDcn401AuxDevice::HaikuDcn401AuxDevice()
	:
	fMappedArea(-1),
	fMmioBase(nullptr),
	fOwnsMapping(false),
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
	if (HasPendingCleanup())
		return B_BUSY;
	if (dcnRegOffsets == nullptr || offsetCount == 0
		|| offsetCount > kMaxRegisterOffsets) {
		return B_BAD_VALUE;
	}

	area_id mappedArea = -1;
	volatile uint8_t* mmioBase = nullptr;
	status_t status = MapDcn401RegisterBar(registerBar, &mappedArea,
		&mmioBase);
	if (status != B_OK)
		return status;
	return InitializeWithBase(mmioBase, (size_t)registerBar.size,
		mappedArea, true, auxInstance, dcnRegOffsets, offsetCount);
}


status_t
HaikuDcn401AuxDevice::InitializeMapped(volatile uint8_t* mmioBase,
	size_t mmioSize, uint8_t auxInstance, const uint32_t* dcnRegOffsets,
	size_t offsetCount)
{
	return InitializeWithBase(mmioBase, mmioSize, -1, false, auxInstance,
		dcnRegOffsets, offsetCount);
}


status_t
HaikuDcn401AuxDevice::InitializeWithBase(volatile uint8_t* mmioBase,
	size_t mmioSize, area_id mappedArea, bool ownsMapping,
	uint8_t auxInstance, const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	if (HasPendingCleanup())
		return B_BUSY;

	// Take ownership before any operation that can fail. Shutdown() can then
	// retry a failed delete_area() instead of losing the BAR area identifier.
	fMappedArea = mappedArea;
	fMmioBase = mmioBase;
	fOwnsMapping = ownsMapping;

	if (!fPlatformOps.IsValid()) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_NO_MEMORY;
	}
	if (mmioBase == nullptr || mmioSize < sizeof(uint32_t)
		|| dcnRegOffsets == nullptr || offsetCount == 0
		|| offsetCount > kMaxRegisterOffsets) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_BAD_VALUE;
	}

	Dcn401AuxRegisterMap registerMap = {};
	if (!Dcn401Navi48AuxRegisterMap(auxInstance, &registerMap)
		|| registerMap.baseIndex >= offsetCount) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_BAD_VALUE;
	}
	memcpy(fDcnRegOffsets, dcnRegOffsets,
		offsetCount * sizeof(fDcnRegOffsets[0]));

	fWindow = new(std::nothrow) Dcn401AuxMmioWindow(fMmioBase,
		mmioSize, fDcnRegOffsets, offsetCount, fPlatformOps);
	if (fWindow == nullptr) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_NO_MEMORY;
	}

	fHardware = new(std::nothrow) Dcn401AuxMmioHardware(*fWindow,
		registerMap);
	if (fHardware == nullptr) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_NO_MEMORY;
	}

	fBackend = new(std::nothrow) Dcn401AuxBackend(*fHardware);
	if (fBackend == nullptr) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_NO_MEMORY;
	}

	fChannel = new(std::nothrow) DpAuxChannel(*fBackend);
	if (fChannel == nullptr) {
		status_t cleanupStatus = Shutdown();
		return cleanupStatus != B_OK ? cleanupStatus : B_NO_MEMORY;
	}
	return B_OK;
}

status_t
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

	if (fOwnsMapping && fMappedArea >= B_OK) {
		status_t status = UnmapDcn401RegisterBar(fMappedArea);
		if (status != B_OK)
			return status;
	}
	fMappedArea = -1;
	fMmioBase = nullptr;
	fOwnsMapping = false;
	memset(fDcnRegOffsets, 0, sizeof(fDcnRegOffsets));
	return B_OK;
}


DpAuxChannel*
HaikuDcn401AuxDevice::Channel() const
{
	return fChannel;
}


Dcn401AuxRegisterIo*
HaikuDcn401AuxDevice::RegisterIo() const
{
	return fChannel != nullptr ? fWindow : nullptr;
}


bool
HaikuDcn401AuxDevice::IsInitialized() const
{
	return fChannel != nullptr;
}


bool
HaikuDcn401AuxDevice::HasPendingCleanup() const
{
	return fChannel != nullptr || fBackend != nullptr || fHardware != nullptr
		|| fWindow != nullptr || (fOwnsMapping && fMappedArea >= B_OK);
}

} // namespace amdgpu_rdna4
