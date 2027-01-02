#include "../display/dp21/dcn401_aux_backend.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeDcn401AuxHardware : public Dcn401AuxHardware {
public:
	FakeDcn401AuxHardware()
		:
		fSubmitStatus(Dcn401AuxIoStatus::Ok),
		fPollStatus(Dcn401AuxPollStatus::Complete),
		fPendingPolls(0),
		fPolls(0),
		fResets(0),
		fDelayTotal(0),
		fRequest(0),
		fAddress(0),
		fSize(0),
		fTxFirst(0)
	{
		memset(&fResult, 0, sizeof(fResult));
	}

	Dcn401AuxIoStatus Submit(uint8_t request, uint32_t address,
		const uint8_t* txData, uint8_t size)
	{
		fRequest = request;
		fAddress = address;
		fSize = size;
		fTxFirst = txData != nullptr && size != 0 ? txData[0] : 0;
		return fSubmitStatus;
	}

	Dcn401AuxPollStatus Poll(Dcn401AuxResult& result)
	{
		++fPolls;
		if (fPendingPolls != 0) {
			--fPendingPolls;
			return Dcn401AuxPollStatus::Pending;
		}
		if (fPollStatus == Dcn401AuxPollStatus::Complete)
			result = fResult;
		return fPollStatus;
	}

	void AbortAndReset() { ++fResets; }
	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }

	Dcn401AuxIoStatus fSubmitStatus;
	Dcn401AuxPollStatus fPollStatus;
	uint32_t fPendingPolls;
	uint32_t fPolls;
	uint32_t fResets;
	uint32_t fDelayTotal;
	uint8_t fRequest;
	uint32_t fAddress;
	uint8_t fSize;
	uint8_t fTxFirst;
	Dcn401AuxResult fResult;
};

int
main()
{
	FakeDcn401AuxHardware hardware;
	Dcn401AuxBackend backend(hardware, 3, 5);
	uint8_t bytes[4] = {0x11, 0x22, 0x33, 0x44};
	DpAuxMessage message = {kDpAuxNativeWrite, 0x12345, bytes, 4, 0, 0};

	hardware.fPendingPolls = 2;
	hardware.fResult.reply = kDpAuxNativeReplyAck;
	hardware.fResult.transferred = 4;
	assert(backend.Transfer(message) == 0);
	assert(hardware.fAddress == 0x12345 && hardware.fSize == 4);
	assert(hardware.fTxFirst == 0x11);
	assert(hardware.fPolls == 3 && hardware.fDelayTotal == 10);
	assert(message.transferred == 4);

	uint8_t readData[2] = {};
	message = {kDpAuxNativeRead, 0x200, readData, 2, 0, 0};
	hardware.fResult.transferred = 2;
	hardware.fResult.data[0] = 0xaa;
	hardware.fResult.data[1] = 0x55;
	hardware.fPendingPolls = 0;
	hardware.fPolls = 0;
	assert(backend.Transfer(message) == 0);
	assert(readData[0] == 0xaa && readData[1] == 0x55);

	message = {kDpAuxI2cRead | kDpAuxI2cMot, 0x50, readData, 2, 0, 0};
	hardware.fResult.transferred = 2;
	hardware.fResult.data[0] = 0x12;
	hardware.fResult.data[1] = 0x34;
	assert(backend.Transfer(message) == 0);
	assert(readData[0] == 0x12 && readData[1] == 0x34);

	hardware.fSubmitStatus = Dcn401AuxIoStatus::Busy;
	assert(backend.Transfer(message) == -2);
	hardware.fSubmitStatus = Dcn401AuxIoStatus::Ok;

	hardware.fPollStatus = Dcn401AuxPollStatus::Pending;
	hardware.fPolls = 0;
	assert(backend.Transfer(message) == -3);
	assert(hardware.fResets == 1);
	hardware.fPollStatus = Dcn401AuxPollStatus::Error;
	assert(backend.Transfer(message) == -1);
	assert(hardware.fResets == 2);

	message.size = 17;
	assert(backend.Transfer(message) == -1);
	message.size = 1;
	message.request = 0x0a;
	assert(backend.Transfer(message) == -1);
	return 0;
}
