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
		fSourceReady(false),
		fSourceEnabled(false),
		fFailRead(false),
		fFailWrite(false),
		fAutoDetect(true),
		fContradictoryStatus(false),
		fReadCount(0),
		fWriteCount(0)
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
				if (address == kDpFecCapabilityAddress) {
					message.buffer[i] = fCapability;
				} else if (address == kDpFecStatusAddress) {
					if (fContradictoryStatus) {
						fStatus = kDpFecDecodeEnabledDetected
							| kDpFecDecodeDisabledDetected;
					} else if (fAutoDetect && fSinkReady && fSourceEnabled) {
						fStatus |= kDpFecDecodeEnabledDetected;
					} else if (fAutoDetect && !fSinkReady
						&& !fSourceEnabled) {
						fStatus |= kDpFecDecodeDisabledDetected;
					}
					message.buffer[i] = fStatus;
				} else {
					message.buffer[i] = 0;
				}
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
				if (address == kDpFecConfigurationAddress) {
					fSinkReady = (message.buffer[i] & kDpFecReady) != 0;
				} else if (address == kDpFecStatusAddress) {
					fStatus &= (uint8_t)~message.buffer[i];
				}
			}
			return 0;
		}
		return -1;
	}

	void DelayMicroseconds(uint32_t delay) {}

	uint8_t fCapability;
	uint8_t fStatus;
	bool fSinkReady;
	bool fSourceReady;
	bool fSourceEnabled;
	bool fFailRead;
	bool fFailWrite;
	bool fAutoDetect;
	bool fContradictoryStatus;
	uint32_t fReadCount;
	uint32_t fWriteCount;
};

class FakeDpFecSource : public DpFecSourceOps {
public:
	explicit FakeDpFecSource(FakeDpFecAux& aux)
		:
		fAux(aux),
		fReady(false),
		fEnabled(false),
		fFailReady(false),
		fFailEnable(false),
		fFailDisable(false),
		fDelays(0)
	{
	}

	bool SetSourceFecReady(bool ready)
	{
		if (ready && fFailReady)
			return false;
		fReady = ready;
		fAux.fSourceReady = ready;
		return true;
	}

	bool SetSourceFecEnabled(bool enabled)
	{
		if ((enabled && fFailEnable) || (!enabled && fFailDisable))
			return false;
		fEnabled = enabled;
		fAux.fSourceEnabled = enabled;
		return true;
	}

	void DelayMicroseconds(uint32_t delay) { fDelays += delay; }

	FakeDpFecAux& fAux;
	bool fReady;
	bool fEnabled;
	bool fFailReady;
	bool fFailEnable;
	bool fFailDisable;
	uint32_t fDelays;
};

int
main()
{
	FakeDpFecAux backend;
	DpAuxChannel aux(backend);
	FakeDpFecSource source(backend);
	DpFecController fec(aux, source);

	assert(fec.EnableAfterTraining() == DpFecResult::InvalidArgument);
	assert(fec.Prepare() == DpFecResult::Ok);
	assert(fec.State() == DpFecState::Ready);
	assert(source.fReady && !source.fEnabled);
	assert(backend.fSinkReady && !backend.fSourceEnabled);

	assert(fec.EnableAfterTraining() == DpFecResult::Ok);
	assert(fec.State() == DpFecState::Enabled);
	assert(source.fEnabled && backend.fSourceEnabled);
	assert((backend.fStatus & kDpFecDecodeEnabledDetected) != 0);
	assert(source.fDelays >= 7);

	assert(fec.Disable() == DpFecResult::Ok);
	assert(fec.State() == DpFecState::NotReady);
	assert(!source.fReady && !source.fEnabled);
	assert(!backend.fSinkReady && !backend.fSourceEnabled);
	assert((backend.fStatus & kDpFecDecodeDisabledDetected) != 0);

	backend.fCapability = 0;
	assert(fec.Prepare() == DpFecResult::NotSupported);
	backend.fCapability = kDpFecCapable;

	FakeDpFecAux timeoutBackend;
	DpAuxChannel timeoutAux(timeoutBackend);
	FakeDpFecSource timeoutSource(timeoutBackend);
	DpFecController timeoutFec(timeoutAux, timeoutSource);
	assert(timeoutFec.Prepare() == DpFecResult::Ok);
	timeoutBackend.fAutoDetect = false;
	assert(timeoutFec.EnableAfterTraining(2, 10)
		== DpFecResult::EnableTimeout);
	assert(timeoutFec.State() == DpFecState::NotReady);
	assert(!timeoutSource.fEnabled && !timeoutSource.fReady);
	assert(!timeoutBackend.fSinkReady);

	FakeDpFecAux sourceErrorBackend;
	DpAuxChannel sourceErrorAux(sourceErrorBackend);
	FakeDpFecSource sourceError(sourceErrorBackend);
	sourceError.fFailReady = true;
	DpFecController sourceErrorFec(sourceErrorAux, sourceError);
	assert(sourceErrorFec.Prepare() == DpFecResult::SourceError);
	assert(!sourceErrorBackend.fSinkReady);

	FakeDpFecAux enableErrorBackend;
	DpAuxChannel enableErrorAux(enableErrorBackend);
	FakeDpFecSource enableError(enableErrorBackend);
	DpFecController enableErrorFec(enableErrorAux, enableError);
	assert(enableErrorFec.Prepare() == DpFecResult::Ok);
	enableError.fFailEnable = true;
	assert(enableErrorFec.EnableAfterTraining()
		== DpFecResult::SourceError);
	assert(enableErrorFec.State() == DpFecState::NotReady);
	assert(!enableErrorBackend.fSinkReady && !enableErrorSource.fReady);

	FakeDpFecAux invalidStatusBackend;
	DpAuxChannel invalidStatusAux(invalidStatusBackend);
	FakeDpFecSource invalidStatusSource(invalidStatusBackend);
	DpFecController invalidStatusFec(invalidStatusAux, invalidStatusSource);
	assert(invalidStatusFec.Prepare() == DpFecResult::Ok);
	invalidStatusBackend.fContradictoryStatus = true;
	assert(invalidStatusFec.EnableAfterTraining() == DpFecResult::InvalidStatus);
	assert(invalidStatusFec.State() == DpFecState::NotReady);

	FakeDpFecAux auxErrorBackend;
	DpAuxChannel auxErrorAux(auxErrorBackend);
	FakeDpFecSource auxErrorSource(auxErrorBackend);
	auxErrorBackend.fFailRead = true;
	DpFecController auxErrorFec(auxErrorAux, auxErrorSource);
	assert(auxErrorFec.Prepare() == DpFecResult::AuxError);

	assert(fec.Prepare() == DpFecResult::Ok);
	assert(fec.Disable(0, 10) == DpFecResult::InvalidArgument);
	return 0;
}
