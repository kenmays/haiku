#include "dcn401_aux_backend.h"

#include <string.h>

namespace amdgpu_rdna4 {

Dcn401AuxBackend::Dcn401AuxBackend(Dcn401AuxHardware& hardware,
	uint32_t pollLimit, uint32_t pollDelayUs)
	:
	fHardware(hardware),
	fPollLimit(pollLimit),
	fPollDelayUs(pollDelayUs)
{
}


int32_t
Dcn401AuxBackend::Transfer(DpAuxMessage& message)
{
	if (message.size > kDpAuxMaxPayload
		|| (message.size != 0 && message.buffer == nullptr)
		|| message.address > 0xfffff || fPollLimit == 0) {
		return -1;
	}

	message.reply = 0;
	message.transferred = 0;

	const uint8_t* txData = nullptr;
	if (message.size != 0
		&& (message.request & 0x09) != kDpAuxNativeRead
		&& (message.request & 0x03) != kDpAuxI2cRead) {
		txData = message.buffer;
	}

	const Dcn401AuxIoStatus submit = fHardware.Submit(message.request,
		message.address, txData, (uint8_t)message.size);
	if (submit != Dcn401AuxIoStatus::Ok) {
		if (submit == Dcn401AuxIoStatus::Busy)
			return -2;
		return -1;
	}

	for (uint32_t poll = 0; poll < fPollLimit; ++poll) {
		Dcn401AuxResult result = {};
		const Dcn401AuxPollStatus status = fHardware.Poll(result);
		if (status == Dcn401AuxPollStatus::Complete) {
			if (result.transferred > message.size
				|| result.transferred > kDpAuxMaxPayload) {
				fHardware.AbortAndReset();
				return -1;
			}
			message.reply = result.reply;
			message.transferred = result.transferred;
			if (message.buffer != nullptr && result.transferred != 0
				&& (message.request & 0x09) == kDpAuxNativeRead
				|| (message.buffer != nullptr && result.transferred != 0
					&& (message.request & 0x03) == kDpAuxI2cRead)) {
				memcpy(message.buffer, result.data, result.transferred);
			}
			return 0;
		}
		if (status == Dcn401AuxPollStatus::Error) {
			fHardware.AbortAndReset();
			return -1;
		}
		fHardware.DelayMicroseconds(fPollDelayUs);
	}

	fHardware.AbortAndReset();
	return -3;
}


void
Dcn401AuxBackend::DelayMicroseconds(uint32_t delay)
{
	fHardware.DelayMicroseconds(delay);
}

} // namespace amdgpu_rdna4
