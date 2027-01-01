#include "haiku_hpd_monitor.h"

#include <new>

namespace amdgpu_rdna4 {

HaikuDcn401HpdMonitor::HaikuDcn401HpdMonitor()
	:
	fInitialized(false)
{
	for (uint8_t i = 0; i < 4; ++i) {
		fControllers[i] = nullptr;
		fPollers[i] = nullptr;
	}
}


HaikuDcn401HpdMonitor::~HaikuDcn401HpdMonitor()
{
	if (fInitialized || fControllers[0] != nullptr || fPollers[0] != nullptr)
		panic("amdgpu_rdna4: destroying HPD monitor before Shutdown()");
}


bool
HaikuDcn401HpdMonitor::Initialize(Dcn401AuxRegisterIo* registerIo)
{
	if (registerIo == nullptr || fInitialized)
		return false;

	for (uint8_t source = 0; source < 4; ++source) {
		Dcn401HpdInterruptMap map = {};
		if (!BuildDcn401HpdInterruptMap(source, &map))
			goto fail;
		fControllers[source] = new(std::nothrow)
			Dcn401HpdInterruptController(*registerIo, map);
		if (fControllers[source] == nullptr)
			goto fail;
		fPollers[source] = new(std::nothrow)
			Dcn401HpdPollingService(*fControllers[source]);
		if (fPollers[source] == nullptr)
			goto fail;
	}
	fInitialized = true;
	return true;

fail:
	for (uint8_t i = 0; i < 4; ++i) {
		delete fPollers[i];
		fPollers[i] = nullptr;
		delete fControllers[i];
		fControllers[i] = nullptr;
	}
	return false;
}


bool
HaikuDcn401HpdMonitor::Shutdown()
{
	for (uint8_t i = 0; i < 4; ++i) {
		delete fPollers[i];
		fPollers[i] = nullptr;
		delete fControllers[i];
		fControllers[i] = nullptr;
	}
	fInitialized = false;
	return true;
}


bool
HaikuDcn401HpdMonitor::IsInitialized() const
{
	return fInitialized;
}


Dcn401HpdIrqStatus
HaikuDcn401HpdMonitor::Poll(uint8_t hpdSource, bool* changed,
	bool* connected)
{
	if (!fInitialized || hpdSource >= 4 || fPollers[hpdSource] == nullptr)
		return Dcn401HpdIrqStatus::InvalidArgument;
	return fPollers[hpdSource]->Poll(changed, connected);
}


void
HaikuDcn401HpdMonitor::Reset()
{
	for (uint8_t i = 0; i < 4; ++i) {
		if (fPollers[i] != nullptr)
			fPollers[i]->Reset();
	}
}

} // namespace amdgpu_rdna4
