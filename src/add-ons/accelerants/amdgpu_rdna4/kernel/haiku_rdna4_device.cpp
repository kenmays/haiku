#include "haiku_rdna4_device.h"
#include "haiku_discovery_bootstrap.h"

#include <string.h>

namespace amdgpu_rdna4 {

HaikuRdna4Device::HaikuRdna4Device()
	:
	fLease(),
	fAux(),
	fRegisterBar()
{
}


HaikuRdna4Device::~HaikuRdna4Device()
{
	(void)Shutdown();
}


status_t
HaikuRdna4Device::AcquirePci(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar)
{
	if (fLease.IsAcquired() || fAux.IsInitialized())
		return B_BUSY;

	status_t status = fLease.Acquire(pci, info, registerBar);
	if (status == B_OK)
		fRegisterBar = registerBar;
	return status;
}


status_t
HaikuRdna4Device::ReadDiscoveryBootstrap(
	DiscoveryBootstrapRegisters* registers) const
{
	if (!fLease.IsMapped() || fRegisterBar.size > SIZE_MAX)
		return B_NOT_ALLOWED;

	HaikuDiscoveryBootstrapReader reader(fLease.MmioBase(),
		(size_t)fRegisterBar.size);
	return reader.Read(registers);
}


status_t
HaikuRdna4Device::InitializeAux(uint8_t auxInstance,
	const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	if (!fLease.IsAcquired() || !fLease.IsMapped())
		return B_NOT_ALLOWED;
	if (fAux.IsInitialized())
		return B_BUSY;

	return fAux.InitializeMapped(fLease.MmioBase(),
		(size_t)fRegisterBar.size, auxInstance, dcnRegOffsets, offsetCount);
}


status_t
HaikuRdna4Device::Initialize(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar, uint8_t auxInstance,
	const uint32_t* dcnRegOffsets, size_t offsetCount)
{
	status_t status = AcquirePci(pci, info, registerBar);
	if (status != B_OK)
		return status;

	status = InitializeAux(auxInstance, dcnRegOffsets, offsetCount);
	if (status != B_OK)
		(void)Shutdown();
	return status;
}


status_t
HaikuRdna4Device::Shutdown()
{
	fAux.Shutdown();
	status_t status = fLease.Release();
	if (status == B_OK)
		memset(&fRegisterBar, 0, sizeof(fRegisterBar));
	return status;
}


bool
HaikuRdna4Device::IsPciAcquired() const
{
	return fLease.IsAcquired() && fLease.IsMapped();
}


volatile uint8_t*
HaikuRdna4Device::MmioBase() const
{
	return fLease.IsMapped() ? fLease.MmioBase() : nullptr;
}


size_t
HaikuRdna4Device::MmioSize() const
{
	return fLease.IsMapped() && fRegisterBar.size <= SIZE_MAX
		? (size_t)fRegisterBar.size : 0;
}


bool
HaikuRdna4Device::IsAuxInitialized() const
{
	return fAux.IsInitialized();
}


bool
HaikuRdna4Device::IsInitialized() const
{
	return IsPciAcquired() && IsAuxInitialized();
}


DpAuxChannel*
HaikuRdna4Device::AuxChannel() const
{
	return IsInitialized() ? fAux.Channel() : nullptr;
}

} // namespace amdgpu_rdna4
