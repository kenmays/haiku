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
	Dcn401DiscoveryRegisterStatus status = fReader->ApplyTmrSnapshot(
		snapshot, inputs);
	if (status != Dcn401DiscoveryRegisterStatus::Ok)
		return status;

	inputs->defaultVramSignatureValid = false;
	if (snapshot.vramSizeBytes >= kDiscoveryTmrOffset) {
		uint32_t signature = 0;
		const VramReadStatus readStatus = ReadVramViaMmIndex(*this,
			snapshot.vramSizeBytes - kDiscoveryTmrOffset,
			&signature, sizeof(signature));
		if (readStatus == VramReadStatus::Ok)
			inputs->defaultVramSignatureValid = signature == kIpDiscoveryBinarySignature;
	}
	return Dcn401DiscoveryRegisterStatus::Ok;
}


bool
HaikuDcn401DiscoveryRegisters::Lock()
{
	return fWindow != nullptr && fWindow->Lock();
}


void
HaikuDcn401DiscoveryRegisters::Unlock()
{
	if (fWindow != nullptr)
		fWindow->Unlock();
}


bool
HaikuDcn401DiscoveryRegisters::ReadRegister(uint32_t index,
	uint32_t* value)
{
	return fWindow != nullptr && fWindow->Read32(0, index, value);
}


bool
HaikuDcn401DiscoveryRegisters::WriteRegister(uint32_t index,
	uint32_t value)
{
	return fWindow != nullptr && fWindow->Write32(0, index, value);
}


VramReadStatus
HaikuDcn401DiscoveryRegisters::ReadVram(uint64_t offset,
	void* destination, size_t size)
{
	return ReadVramViaMmIndex(*this, offset, destination, size);
}

} // namespace amdgpu_rdna4
