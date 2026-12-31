#include "../display/dp21/dp_aux.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeAuxBackend : public DpAuxBackend {
public:
	FakeAuxBackend()
		:
		fDeferCount(0),
		fShortRead(false),
		fNack(false),
		fI2cDeferCount(0),
		fI2cNack(false),
		fSawSegmentOne(false),
		fSegmentValue(0xff),
		fCalls(0),
		fDelays(0),
		fLastRequest(0),
		fLastAddress(0),
		fEdidByte(0)
	{
		memset(fEdid, 0, sizeof(fEdid));
		fEdid[0] = 0x00; fEdid[1] = 0xff; fEdid[2] = 0xff;
		fEdid[3] = 0xff; fEdid[4] = 0xff; fEdid[5] = 0xff;
		fEdid[6] = 0xff; fEdid[7] = 0x00;
		fEdid[126] = 1;
		uint8_t sum = 0;
		for (size_t i = 0; i < 127; ++i)
			sum += fEdid[i];
		fEdid[127] = (uint8_t)(0 - sum);
	}

	int32_t Transfer(DpAuxMessage& message)
	{
		++fCalls;
		fLastRequest = message.request;
		fLastAddress = message.address;

		if (fNack) {
			message.reply = kDpAuxNativeReplyNack;
			return 0;
		}
		if (fI2cNack && (message.request & 0x08) == 0) {
			message.reply = kDpAuxNativeReplyAck | kDpAuxI2cReplyNack;
			return 0;
		}
		if (fI2cDeferCount > 0 && (message.request & 0x08) == 0) {
			--fI2cDeferCount;
			message.reply = kDpAuxNativeReplyAck | kDpAuxI2cReplyDefer;
			return 0;
		}
		if (message.address == 0x30 && message.size == 1
			&& message.buffer != nullptr) {
			fSegmentValue = message.buffer[0];
			if (fSegmentValue == 1)
				fSawSegmentOne = true;
		}
		if (fDeferCount > 0) {
			--fDeferCount;
			message.reply = kDpAuxNativeReplyDefer;
			return 0;
		}

		message.reply = kDpAuxNativeReplyAck | kDpAuxI2cReplyAck;
		message.transferred = message.size;
		if (message.size > 0 && message.buffer != nullptr) {
			if ((message.request & 0x03) == kDpAuxI2cRead
				&& message.address == 0x50) {
				for (size_t i = 0; i < message.size; ++i)
					message.buffer[i] = fEdid[fEdidByte++ % 128];
			} else if ((message.request & 0x0f) == kDpAuxNativeRead) {
				memset(message.buffer, 0x5a, message.size);
			}
		}
		if (fShortRead && message.size > 0) {
			message.transferred--;
			fShortRead = false;
		}
		return 0;
	}

	void DelayMicroseconds(uint32_t)
	{
		++fDelays;
	}

	uint32_t fDeferCount;
	bool fShortRead;
	bool fNack;
	uint32_t fI2cDeferCount;
	bool fI2cNack;
	bool fSawSegmentOne;
	uint8_t fSegmentValue;
	uint32_t fCalls;
	uint32_t fDelays;
	uint8_t fLastRequest;
	uint32_t fLastAddress;
	uint8_t fEdid[128];
	size_t fEdidByte;
};

int
main()
{
	FakeAuxBackend backend;
	DpAuxChannel aux(backend);
	uint8_t data[32] = {};

	backend.fDeferCount = 2;
	assert(aux.NativeRead(0x100, data, sizeof(data)) == DpAuxStatus::Ok);
	assert(backend.fDelays == 2);
	assert(data[0] == 0x5a && data[31] == 0x5a);

	backend.fNack = true;
	assert(aux.NativeRead(0, data, 1) == DpAuxStatus::NativeNack);
	backend.fNack = false;

	backend.fShortRead = true;
	assert(aux.NativeRead(0, data, 1) == DpAuxStatus::ShortTransfer);

	uint8_t edid[128] = {};
	backend.fEdidByte = 0;
	assert(aux.ReadEdidBlock(0, edid) == DpAuxStatus::Ok);
	assert(edid[0] == 0x00 && edid[1] == 0xff);
	assert(backend.fLastAddress == 0x50);
	assert((backend.fLastRequest & kDpAuxI2cMot) == 0);

	backend.fI2cDeferCount = 2;
	uint8_t i2cByte = 0x5a;
	assert(aux.I2cWrite(0x50, &i2cByte, 1, true) == DpAuxStatus::Ok);
	assert(backend.fDelays >= 4);
	backend.fI2cNack = true;
	assert(aux.I2cRead(0x50, data, 1, false) == DpAuxStatus::I2cNack);
	backend.fI2cNack = false;

	backend.fEdidByte = 0;
	assert(aux.ReadEdidBlock(2, edid) == DpAuxStatus::Ok);
	assert(backend.fSawSegmentOne);
	assert(backend.fSegmentValue == 1);
	// Reading a block in segment zero must actively reset the retained
	// E-DDC segment pointer after a previous high-segment access.
	assert(aux.ReadEdidBlock(0, edid) == DpAuxStatus::Ok);
	assert(backend.fSegmentValue == 0);

	uint8_t fullEdid[256] = {};
	size_t bytesRequired = 0;
	backend.fEdidByte = 0;
	assert(aux.ReadEdid(fullEdid, sizeof(fullEdid), &bytesRequired)
		== DpAuxStatus::Ok);
	assert(bytesRequired == sizeof(fullEdid));
	assert(fullEdid[126] == 1);
	assert(aux.ReadEdid(fullEdid, 128, &bytesRequired)
		== DpAuxStatus::BufferTooSmall);
	assert(bytesRequired == sizeof(fullEdid));

	assert(aux.NativeRead(0x100000, data, 1)
		== DpAuxStatus::InvalidArgument);
	assert(aux.NativeRead(0xfffff, data, 2)
		== DpAuxStatus::InvalidArgument);
	assert(aux.I2cRead(0x80, data, 1, false)
		== DpAuxStatus::InvalidArgument);

	return 0;
}
