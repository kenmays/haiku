#include "../display/hdmi/scdc.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeScdcTransport : public ScdcTransport {
public:
	FakeScdcTransport()
		:
		fReadResult(-1),
		fWriteResult(-1),
		fReadAddress(0),
		fWriteAddress(0),
		fReadCount(0),
		fWriteCount(0)
	{
		memset(fRegisters, 0, sizeof(fRegisters));
	}

	int32_t Read(uint8_t address, uint8_t reg, uint8_t* buffer,
		size_t size)
	{
		fReadAddress = address;
		fRegisterPointer = reg;
		++fReadCount;
		if (fReadResult >= 0)
			return fReadResult;
		for (size_t i = 0; i < size; ++i)
			buffer[i] = fRegisters[fRegisterPointer + i];
		return (int32_t)size;
	}

	int32_t Write(uint8_t address, uint8_t reg, const uint8_t* buffer,
		size_t size)
	{
		fWriteAddress = address;
		fRegisterPointer = reg;
		++fWriteCount;
		if (fWriteResult >= 0)
			return fWriteResult;
		for (size_t i = 0; i < size; ++i)
			fRegisters[reg + i] = buffer[i];
		return (int32_t)size;
	}

	int32_t fReadResult;
	int32_t fWriteResult;
	uint8_t fReadAddress;
	uint8_t fWriteAddress;
	uint32_t fReadCount;
	uint32_t fWriteCount;
	uint8_t fRegisterPointer;
	uint8_t fRegisters[256];
};

int
main()
{
	FakeScdcTransport transport;
	ScdcChannel scdc(transport);

	transport.fRegisters[kScdcSinkVersion] = 1;
	uint8_t version = 0;
	assert(scdc.ReadSinkVersion(&version) == ScdcStatus::Ok);
	assert(version == 1);
	assert(transport.fReadAddress == kHdmiScdcI2cAddress);

	assert(scdc.WriteSourceVersion(1) == ScdcStatus::Ok);
	assert(transport.fRegisters[kScdcSourceVersion] == 1);

	uint8_t update = 0;
	transport.fRegisters[kScdcUpdate0] = 0x21;
	assert(scdc.ReadUpdateFlags(&update) == ScdcStatus::Ok);
	assert(update == 0x21);
	assert(scdc.ClearUpdateFlags(kScdcUpdateFltUpdate) == ScdcStatus::Ok);
	assert(transport.fRegisters[kScdcUpdate0] == kScdcUpdateFltUpdate);
	transport.fRegisters[kScdcLtpRequest] = 0x53;
	transport.fRegisters[kScdcStatusFlags2] = 0x24;
	uint8_t ltp[4] = {};
	assert(scdc.ReadLtpRequests(ltp) == ScdcStatus::Ok);
	assert(ltp[0] == 3 && ltp[1] == 5
		&& ltp[2] == 4 && ltp[3] == 2);

	assert(scdc.ConfigureTmds(true, true) == ScdcStatus::Ok);
	assert(transport.fRegisters[kScdcTmdsConfig]
		== (kScdcTmdsScramblingEnable | kScdcTmdsClockRatio40));
	bool detected = false;
	transport.fRegisters[kScdcScramblerStatus] = 1;
	assert(scdc.ReadScramblerStatus(&detected) == ScdcStatus::Ok);
	assert(detected);

	assert(scdc.ConfigureFrl(ScdcFrlRate::Rate12G4L, 3)
		== ScdcStatus::Ok);
	assert(transport.fRegisters[kScdcConfig1] == 0x36);
	assert(scdc.ConfigureFrl((ScdcFrlRate)7, 0)
		== ScdcStatus::UnsupportedRate);
	assert(scdc.ConfigureFrl(ScdcFrlRate::Rate3G3L, 16)
		== ScdcStatus::UnsupportedRate);

	transport.fRegisters[kScdcStatusFlags0] = kScdcFltReady
		| kScdcClockDetect | (1 << 1) | (1 << 2);
	transport.fRegisters[kScdcLtpRequest] = 0x53;
	transport.fRegisters[kScdcStatusFlags2] = 0x24;
	ScdcStatusFlags flags = {};
	assert(scdc.ReadFrlStatus(&flags) == ScdcStatus::Ok);
	assert(flags.clockDetected && flags.fltReady);
	assert(flags.channelLockBits == 0x06);
	assert(!flags.dscDecodeFail);
	assert(flags.laneTrainingPattern[0] == 3);
	assert(flags.laneTrainingPattern[1] == 5);
	assert(flags.laneTrainingPattern[2] == 4);
	assert(flags.laneTrainingPattern[3] == 2);

	assert(scdc.ReadSinkVersion(nullptr) == ScdcStatus::InvalidArgument);
	assert(scdc.ReadFrlStatus(nullptr) == ScdcStatus::InvalidArgument);
	assert(scdc.ReadLtpRequests(nullptr) == ScdcStatus::InvalidArgument);

	transport.fReadResult = 0;
	assert(scdc.ReadSinkVersion(&version) == ScdcStatus::TransportError);
	transport.fReadResult = -1;
	transport.fWriteResult = 0;
	assert(scdc.WriteSourceVersion(1) == ScdcStatus::TransportError);
	return 0;
}
