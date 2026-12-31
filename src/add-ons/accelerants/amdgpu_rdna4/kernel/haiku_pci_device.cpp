#include "haiku_pci_device.h"

#include <string.h>

namespace amdgpu_rdna4 {

HaikuDcn401DeviceLease::HaikuDcn401DeviceLease()
	:
	fPci(nullptr),
	fMappedArea(-1),
	fMmioBase(nullptr),
	fReserved(false)
{
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fRegisterBar, 0, sizeof(fRegisterBar));
}


HaikuDcn401DeviceLease::~HaikuDcn401DeviceLease()
{
	(void)Release();
}


status_t
HaikuDcn401DeviceLease::Acquire(pci_module_info* pci, const pci_info& info,
	const Dcn401RegisterBar& registerBar)
{
	if (fReserved || fMappedArea >= B_OK)
		return B_BUSY;
	if (pci == nullptr || pci->reserve_device == nullptr
		|| pci->unreserve_device == nullptr || registerBar.barIndex != 5) {
		return B_BAD_VALUE;
	}

	status_t status = pci->reserve_device(info.bus, info.device,
		info.function, "amdgpu_rdna4", this);
	if (status != B_OK)
		return status;

	fPci = pci;
	fInfo = info;
	fRegisterBar = registerBar;
	fReserved = true;

	status = MapDcn401RegisterBar(fRegisterBar, &fMappedArea, &fMmioBase);
	if (status != B_OK) {
		// Release the PCI reservation if mapping failed. If unreserve fails,
		// retain the lease state so the caller can retry Release().
		(void)Release();
		return status;
	}
	return B_OK;
}


status_t
HaikuDcn401DeviceLease::Release()
{
	if (fMappedArea >= B_OK) {
		status_t status = UnmapDcn401RegisterBar(fMappedArea);
		if (status != B_OK)
			return status;
		fMappedArea = -1;
		fMmioBase = nullptr;
	}

	if (fReserved) {
		if (fPci == nullptr || fPci->unreserve_device == nullptr)
			return B_ERROR;
		status_t status = fPci->unreserve_device(fInfo.bus, fInfo.device,
			fInfo.function, "amdgpu_rdna4", this);
		if (status != B_OK)
			return status;
		fReserved = false;
	}
	fPci = nullptr;
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fRegisterBar, 0, sizeof(fRegisterBar));
	return B_OK;
}


bool
HaikuDcn401DeviceLease::IsAcquired() const
{
	return fReserved;
}


bool
HaikuDcn401DeviceLease::IsMapped() const
{
	return fMappedArea >= B_OK && fMmioBase != nullptr;
}


volatile uint8_t*
HaikuDcn401DeviceLease::MmioBase() const
{
	return fMmioBase;
}


area_id
HaikuDcn401DeviceLease::MappedArea() const
{
	return fMappedArea;
}

} // namespace amdgpu_rdna4
