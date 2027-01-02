#include "dcn401_atombios_v17_executor.h"

namespace amdgpu_rdna4 {

Dcn401AtomBiosV17Executor::Dcn401AtomBiosV17Executor(const uint8_t* bios,
	size_t biosSize, Dcn401AtomBiosV17CommandTransport& transport)
	:
	fTransport(transport),
	fTableStatus(AtomBiosCommandTableStatus::InvalidArgument),
	fTableView()
{
	fTableStatus = FindDcn401TransmitterControlV17Table(bios, biosSize,
		&fTableView);
}


bool
Dcn401AtomBiosV17Executor::IsValid() const
{
	return fTableStatus == AtomBiosCommandTableStatus::Ok;
}


AtomBiosCommandTableStatus
Dcn401AtomBiosV17Executor::TableStatus() const
{
	return fTableStatus;
}


bool
Dcn401AtomBiosV17Executor::IsFfePresetSupported(uint8_t preset) const
{
	return IsValid() && preset <= 0x0f
		&& fTransport.IsFfePresetSupported(preset);
}


bool
Dcn401AtomBiosV17Executor::Execute(
	const Dcn401AtomBiosTransmitterControlRequest& request)
{
	if (!IsValid())
		return false;
	if (request.action
			== Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis
		&& !IsFfePresetSupported(request.ffePreset)) {
		return false;
	}
	Dcn401AtomBiosTransmitterControlV17Payload payload = {};
	if (!BuildDcn401AtomBiosV17TransmitterControlPayload(request, &payload))
		return false;
	return fTransport.ExecuteV17Command(fTableView, payload);
}

} // namespace amdgpu_rdna4
