#include "haiku_discovery_registers.h"
#include "ip_discovery.h"

#include <new>

namespace amdgpu_rdna4 {

HaikuDcn401DiscoveryRegisters::HaikuDcn401DiscoveryRegisters()
	:
	fMappedArea(-1),
	fMmioBase(nullptr),
	fGlobalOffsets{0},
	fWindow(nullptr),
	fReader(nullptr),
	fOwnsMapping(false)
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
	if (IsInitialized() || fMappedArea >= B_OK)
		return B_BUSY;
	if (!fPlatformOps.IsValid())
		return B_NO_MEMORY;

	status_t status = MapDcn401RegisterBar(registerBar, &fMappedArea,
		&fMmioBase);
	if (status != B_OK)
		return status;
	fOwnsMapping = true;
	status = InitializeMapped(fMmioBase, (size_t)registerBar.size);
	if (status != B_OK)
		Shutdown();
	return status;
}


status_t
HaikuDcn401DiscoveryRegisters::InitializeMapped(volatile uint8_t* mmioBase,
	size_t mmioSize)
{
	if (IsInitialized() || fWindow != nullptr || fReader != nullptr)
		return B_BUSY;
	if (!fPlatformOps.IsValid())
		return B_NO_MEMORY;
	if (mmioBase == nullptr || mmioSize < sizeof(uint32_t))
		return B_BAD_VALUE;

	fMmioBase = mmioBase;
	fWindow = new(std::nothrow) Dcn401AuxMmioWindow(fMmioBase, mmioSize,
		fGlobalOffsets, 1, fPlatformOps);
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
	if (fOwnsMapping && fMappedArea >= B_OK)
		UnmapDcn401RegisterBar(fMappedArea);
	fMappedArea = -1;
	fMmioBase = nullptr;
	fOwnsMapping = false;
}


bool
HaikuDcn401DiscoveryRegisters::IsInitialized() const
{
	return fReader != nullptr;
}


Dcn401DiscoveryRegisterStatus
HaikuDcn401DiscoveryRegisters::ReadMmhubVramBase(
	const IpDiscoveryInfo& info, uint8_t dieId, uint8_t mmhubInstance,
	uint64_t* vramMcBase)
{
	if (fReader == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;
	return fReader->ReadMmhubVramBase(info, dieId, mmhubInstance,
		vramMcBase);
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
	DiscoveryTmrInputs* inputs)
{
	if (fReader == nullptr)
		return Dcn401DiscoveryRegisterStatus::InvalidArgument;
	return fReader->ApplyTmrSnapshot(snapshot, inputs);
}


} // namespace amdgpu_rdna4
