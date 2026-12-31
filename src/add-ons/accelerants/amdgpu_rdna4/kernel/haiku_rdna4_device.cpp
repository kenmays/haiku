#include "haiku_rdna4_device.h"

namespace amdgpu_rdna4 {

HaikuRdna4Device::HaikuRdna4Device()
	:
	fLease(),
	fAux()
{
}


HaikuRdna4Device::~HaikuRdna4Device()
{
	(void)Shutdown();
}


status_t
HaikuRdna4Device::Initialize(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar, uint8_t auxInstance,
	const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	if (fLease.IsAcquired() || fAux.IsInitialized())
		return B_BUSY;

	status_t status = fLease.Acquire(pci, info, registerBar);
	if (status != B_OK)
		return status;

	status = fAux.InitializeMapped(fLease.MmioBase(),
		(size_t)registerBar.size, auxInstance, dcnRegOffsets, offsetCount);
	if (status != B_OK) {
		fAux.Shutdown();
		(void)fLease.Release();
		return status;
	}
	return B_OK;
}


status_t
HaikuRdna4Device::Shutdown()
{
	fAux.Shutdown();
	return fLease.Release();
}


bool
HaikuRdna4Device::IsInitialized() const
{
	return fLease.IsAcquired() && fLease.IsMapped()
		&& fAux.IsInitialized();
}


DpAuxChannel*
HaikuRdna4Device::AuxChannel() const
{
	return IsInitialized() ? fAux.Channel() : nullptr;
}

} // namespace amdgpu_rdna4
