#include "../display/dp21/dp_fec.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeDpFecAux : public DpAuxBackend {
public:
	FakeDpFecAux()
		:
		fCapability(kDpFecCapable),
		fStatus(0),
		fSinkReady(false),
		fFailRead(false),
		fFailWrite(false),
		fReadCount(0),
		fWriteCount(0),
		fDelays(0)
	{
	}

	int32_t Transfer(DpAuxMessage& message)
	{
		if ((message.request & 0x0f) == kDpAuxNativeRead) {
			if (fFailRead)
				return -1;
			++fReadCount;
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				const uint32_t address = message.address + (uint32_t)i;
				if (address == kDpFecCapabilityAddress)
					message.buffer[i] = fCapability;
				else if (address == kDpFecStatusAddress) {
					if (fContradictoryStatus) {
						fStatus = kDpFecDecodeEnabledDetected
							| kDpFecDecodeDisabledDetected;
					} else if (fAutoDetect && fSinkReady && fSourceEnabled)
						fStatus |= kDpFecDecodeEnabledDetected;
					if (fAutoDetect && !fSinkReady && !fSourceEnabled)
						fStatus |= kDpFecDecodeDisabledDetected;
					message.buffer[i] = fStatus;
				} else
					message.buffer[i] = 0;
			}
			return 0;
		}
		if ((message.request & 0x0f) == kDpAuxNativeWrite) {
			if (fFailWrite)
				return -1;
			++fWriteCount;
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = message.size;
			for (size_t i = 0; i < message.size; ++i) {
				const uint32_t address = message.address + (uint32_t)i;
				if (address == kDpFecConfigurationAddress)
					fSinkReady = (message.buffer[i] & kDpFecReady) != 0;
				else if (address == kDpFecStatusAddress)
					fStatus &= (uint8_t)~message.buffer[i];
			}
			return 0;
		}
		return -1;
	}

	void DelayMicroseconds(uint32_t delay) { fDelays += delay; }

	uint8_t fCapability;
	uint8_t fStatus;
	bool fSinkReady;
	bool fFailRead;
	bool fFailWrite;
	bool fAutoDetect = true;
	bool fContradictoryStatus = false;
	bool fSourceEnabled = false;
	uint32_t fReadCount;
	uint32_t fWriteCount;
	uint32_t fDelays;
};

class FakeDpFecSource : public DpFecSourceOps {
public:
	explicit FakeDpFecSource(FakeDpFecAux& aux)
		: fAux(aux), fEnabled(false), fFail(false), fDelays(0) {}
	bool SetSourceFecEnabled(bool enabled)
	{
		if (fFail)
			return false;
		fEnabled = enabled;
		fAux.fSourceEnabled = enabled;
		return true;
	}
	void DelayMicroseconds(uint32_t delay) { fDelays += delay; }
	FakeDpFecAux& fAux;
	bool fEnabled;
	bool fFail;
	uint32_t fDelays;
};

int
main()
{
	FakeDpFecAux backend;
	DpAuxChannel aux(backend);
	FakeDpFecSource source(backend);
	backend.fSourceEnabled = false;
	DpFecController fec(aux, source);

	assert(fec.Enable() == DpFecResult::Ok);
	assert(source.fEnabled && backend.fSinkReady);
	assert((backend.fStatus & kDpFecDecodeEnabledDetected) != 0);

	assert(fec.Disable() == DpFecResult::Ok);
	assert(!source.fEnabled && !backend.fSinkReady);
	assert((backend.fStatus & kDpFecDecodeDisabledDetected) != 0);

	backend.fCapability = 0;
	assert(fec.Enable() == DpFecResult::NotSupported);
	backend.fCapability = kDpFecCapable;

	FakeDpFecAux timeoutBackend;
	DpAuxChannel timeoutAux(timeoutBackend);
	FakeDpFecSource timeoutSource(timeoutBackend);
	timeoutBackend.fAutoDetect = false;
	DpFecController timeoutFec(timeoutAux, timeoutSource);
	assert(timeoutFec.Enable(2, 10) == DpFecResult::EnableTimeout);
	assert(!timeoutSource.fEnabled && !timeoutBackend.fSinkReady);

	FakeDpFecAux sourceErrorBackend;
	DpAuxChannel sourceErrorAux(sourceErrorBackend);
	FakeDpFecSource sourceError(sourceErrorBackend);
	sourceError.fFail = true;
	DpFecController sourceErrorFec(sourceErrorAux, sourceError);
	assert(sourceErrorFec.Enable() == DpFecResult::SourceError);
	assert(!sourceErrorBackend.fSinkReady);

	FakeDpFecAux invalidStatusBackend;
	DpAuxChannel invalidStatusAux(invalidStatusBackend);
	FakeDpFecSource invalidStatusSource(invalidStatusBackend);
	invalidStatusBackend.fContradictoryStatus = true;
	DpFecController invalidStatusFec(invalidStatusAux, invalidStatusSource);
	assert(invalidStatusFec.Enable() == DpFecResult::InvalidStatus);
	assert(!invalidStatusSource.fEnabled && !invalidStatusBackend.fSinkReady);

	FakeDpFecAux auxErrorBackend;
	DpAuxChannel auxErrorAux(auxErrorBackend);
	FakeDpFecSource auxErrorSource(auxErrorBackend);
	auxErrorBackend.fFailRead = true;
	DpFecController auxErrorFec(auxErrorAux, auxErrorSource);
	assert(auxErrorFec.Enable() == DpFecResult::AuxError);

	assert(fec.Enable(0, 10) == DpFecResult::InvalidArgument);
	return 0;
}
