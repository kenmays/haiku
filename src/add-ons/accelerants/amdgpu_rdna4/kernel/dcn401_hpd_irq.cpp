#include "dcn401_hpd_irq.h"

namespace amdgpu_rdna4 {

bool
BuildDcn401HpdInterruptMap(uint8_t hpdSource, Dcn401HpdInterruptMap* map)
{
	if (map == nullptr || hpdSource >= 4)
		return false;

	Dcn401HpdInterruptMap decoded = {};
	decoded.baseIndex = 2;
	decoded.statusRegister = 0x175a + (uint32_t)hpdSource * 8;
	decoded.controlRegister = decoded.statusRegister + 1;
	decoded.filterRegister = decoded.statusRegister + 4;
	decoded.senseDelayedMask = 0x00000010;
	decoded.interruptEnableMask = 0x00010000;
	decoded.interruptAckMask = 0x00000001;
	decoded.interruptPolarityMask = 0x00000100;
	decoded.connectDelayMask = 0x000000ff;
	decoded.connectDelayShift = 0;
	decoded.disconnectDelayMask = 0x0ff00000;
	decoded.disconnectDelayShift = 20;
	decoded.hpdSource = hpdSource;
	*map = decoded;
	return true;
}


Dcn401HpdInterruptController::Dcn401HpdInterruptController(
	Dcn401AuxRegisterIo& io, const Dcn401HpdInterruptMap& map)
	:
	fIo(io),
	fMap(map)
{
}


bool
Dcn401HpdInterruptController::IsValid() const
{
	return fMap.baseIndex == 2 && fMap.hpdSource < 4
		&& fMap.statusRegister == 0x175a + (uint32_t)fMap.hpdSource * 8
		&& fMap.controlRegister == fMap.statusRegister + 1
		&& fMap.filterRegister == fMap.statusRegister + 4
		&& fMap.senseDelayedMask == 0x10
		&& fMap.interruptEnableMask == 0x10000
		&& fMap.interruptAckMask == 0x1
		&& fMap.interruptPolarityMask == 0x100
		&& fMap.connectDelayMask == 0xff
		&& fMap.disconnectDelayMask == 0x0ff00000;
}


bool
Dcn401HpdInterruptController::Read(uint32_t registerIndex, uint32_t* value)
{
	return fIo.Read32(fMap.baseIndex, registerIndex, value);
}


bool
Dcn401HpdInterruptController::Write(uint32_t registerIndex, uint32_t value)
{
	return fIo.Write32(fMap.baseIndex, registerIndex, value);
}


bool
Dcn401HpdInterruptController::UpdateField(uint32_t registerIndex,
	uint32_t mask, uint8_t shift, uint32_t value)
{
	uint32_t current = 0;
	if (!Read(registerIndex, &current))
		return false;
	current = (current & ~mask) | ((value << shift) & mask);
	return Write(registerIndex, current);
}


Dcn401HpdIrqStatus
Dcn401HpdInterruptController::SetEnabled(bool enabled)
{
	if (!IsValid())
		return Dcn401HpdIrqStatus::InvalidArgument;
	if (!fIo.Lock())
		return Dcn401HpdIrqStatus::Busy;
	const bool success = UpdateField(fMap.controlRegister,
		fMap.interruptEnableMask, 16, enabled ? 1 : 0);
	fIo.Unlock();
	return success ? Dcn401HpdIrqStatus::Ok
		: Dcn401HpdIrqStatus::RegisterIoError;
}


Dcn401HpdIrqStatus
Dcn401HpdInterruptController::ReadSenseDelayed(bool* connected)
{
	if (connected == nullptr)
		return Dcn401HpdIrqStatus::InvalidArgument;
	if (!IsValid())
		return Dcn401HpdIrqStatus::InvalidArgument;
	if (!fIo.Lock())
		return Dcn401HpdIrqStatus::Busy;
	uint32_t status = 0;
	const bool success = Read(fMap.statusRegister, &status);
	if (success)
		*connected = (status & fMap.senseDelayedMask) != 0;
	fIo.Unlock();
	return success ? Dcn401HpdIrqStatus::Ok
		: Dcn401HpdIrqStatus::RegisterIoError;
}


Dcn401HpdIrqStatus
Dcn401HpdInterruptController::AcknowledgeAndRearm(bool* connected)
{
	if (connected == nullptr || !IsValid())
		return Dcn401HpdIrqStatus::InvalidArgument;
	if (!fIo.Lock())
		return Dcn401HpdIrqStatus::Busy;

	uint32_t status = 0;
	if (!Read(fMap.statusRegister, &status)) {
		fIo.Unlock();
		return Dcn401HpdIrqStatus::RegisterIoError;
	}
	const bool currentLevel = (status & fMap.senseDelayedMask) != 0;

	// Match AMD Display Core's dal_irq_service_ack_generic(): preserve
	// the other control fields while asserting the W1C acknowledgement bit.
	uint32_t control = 0;
	if (!Read(fMap.controlRegister, &control)) {
		fIo.Unlock();
		return Dcn401HpdIrqStatus::RegisterIoError;
	}
	control = (control & ~fMap.interruptAckMask)
		| fMap.interruptAckMask;
	if (!Write(fMap.controlRegister, control)
		|| !Read(fMap.controlRegister, &control)) {
		fIo.Unlock();
		return Dcn401HpdIrqStatus::RegisterIoError;
	}
	control = (control & ~fMap.interruptPolarityMask)
		| (currentLevel ? 0 : fMap.interruptPolarityMask);
	const bool success = Write(fMap.controlRegister, control);
	fIo.Unlock();
	if (!success)
		return Dcn401HpdIrqStatus::RegisterIoError;
	*connected = currentLevel;
	return Dcn401HpdIrqStatus::Ok;
}


Dcn401HpdIrqStatus
Dcn401HpdInterruptController::SetFilterCounts(uint8_t connectDelay,
	uint8_t disconnectDelay)
{
	if (!IsValid())
		return Dcn401HpdIrqStatus::InvalidArgument;
	if (!fIo.Lock())
		return Dcn401HpdIrqStatus::Busy;
	uint32_t current = 0;
	if (!Read(fMap.filterRegister, &current)) {
		fIo.Unlock();
		return Dcn401HpdIrqStatus::RegisterIoError;
	}
	current = (current & ~fMap.connectDelayMask)
		| ((uint32_t)connectDelay << fMap.connectDelayShift);
	current = (current & ~fMap.disconnectDelayMask)
		| ((uint32_t)disconnectDelay << fMap.disconnectDelayShift);
	const bool success = Write(fMap.filterRegister, current);
	fIo.Unlock();
	return success ? Dcn401HpdIrqStatus::Ok
		: Dcn401HpdIrqStatus::RegisterIoError;
}


Dcn401HpdPollingService::Dcn401HpdPollingService(
	Dcn401HpdInterruptController& controller)
	:
	fController(controller),
	fHasSample(false),
	fLastConnected(false)
{
}


Dcn401HpdIrqStatus
Dcn401HpdPollingService::Poll(bool* changed, bool* connected)
{
	if (changed == nullptr || connected == nullptr)
		return Dcn401HpdIrqStatus::InvalidArgument;
	bool currentLevel = false;
	const Dcn401HpdIrqStatus status =
		fController.ReadSenseDelayed(&currentLevel);
	if (status != Dcn401HpdIrqStatus::Ok)
		return status;
	*changed = !fHasSample || currentLevel != fLastConnected;
	*connected = currentLevel;
	fLastConnected = currentLevel;
	fHasSample = true;
	return Dcn401HpdIrqStatus::Ok;
}


void
Dcn401HpdPollingService::Reset()
{
	fHasSample = false;
	fLastConnected = false;
}



} // namespace amdgpu_rdna4
