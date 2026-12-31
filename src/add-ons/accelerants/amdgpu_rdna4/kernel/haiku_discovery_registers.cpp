#include "haiku_discovery_registers.h"

#include <new>

#include "../display/dp21/dcn401_aux_mmio.h"

namespace amdgpu_rdna4 {

HaikuDcn401DiscoveryRegisters::HaikuDcn401DiscoveryRegisters()
	:
	fMappedArea(-1),
	fMmioBase(nullptr),
	fGlobalOffsets{0},
	fWindow(nullptr),
	fReader(nullptr)
{
}


HaikuDcn401DiscoveryRegisters::~HaikuDcn401DiscoveryRegisters()
{
	Shutdown();
}


status_t
HaikuDcn401DiscoveryRegisters::Initialize(
	const Dcn401RegisterBar& registerBar)
{
	if (fMappedArea >= B_OK || fWindow != nullptr || fReader != nullptr)
		return B_BUSY;

	status_t status = MapDcn401RegisterBar(registerBar, &fMappedArea,
		&fMmioBase);
	if (status != B_OK)
		return status;

	fWindow = new(std::nothrow) Dcn401AuxMmioWindow(fMmioBase,
		(size_t)registerBar.size, fGlobalOffsets, 1, fPlatformOps);
	if (fWindow == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}

	fReader = new(std::nothrow) Dcn401DiscoveryRegisterReader(*fWindow);
	if (fReader == nullptr) {
		Shutdown();
		return B_NO_MEMORY;
	}

	return B_OK;
}


void
HaikuDcn401DiscoveryRegisters::Shutdown()
{
	delete fReader;
	fReader = nullptr;
	delete fWindow;
	fWindow = nullptr;
	if (fMappedArea >= B_OK)
		UnmapDcn401RegisterBar(fMappedArea);
	fMappedArea = -1;
	fMmioBase = nullptr;
}


Dcn401DiscoveryRegisterStatus
HaikuDcn401DiscoveryRegisters::ReadTmrSnapshot(bool isVirtualFunction,
	Dcn401DiscoveryTmrSnapshot* snapshot)
{
	if (fReader == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;
	return fReader->ReadTmrSnapshot(isVirtualFunction, 2000, 1000,
		snapshot);
}


Dcn401DiscoveryRegisterStatus
HaikuDcn401DiscoveryRegisters::ApplyTmrSnapshot(
	const Dcn401DiscoveryTmrSnapshot& snapshot,
	DiscoveryTmrInputs* inputs) const
{
	if (fReader == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;
	return fReader->ApplyTmrSnapshot(snapshot, inputs);
}

} // namespace amdgpu_rdna4
