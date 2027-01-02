#include "../display/dp21/dp21_caps_aux.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeCapabilityAux : public DpAuxBackend {
public:
	FakeCapabilityAux() : fReadCount(0), fFailAddress(0xffffffff),
		lttprCount(0), fNackLttprCount(false)
	{
		memset(dpcd, 0, sizeof(dpcd));
	}
	int32_t Transfer(DpAuxMessage& message)
	{
		if (message.address == kDpcdPhyRepeaterCount && message.size == 1
			&& message.buffer != nullptr) {
			if (fNackLttprCount || message.address == fFailAddress) {
				message.reply = kDpAuxNativeReplyNack;
				return 0;
			}
			message.buffer[0] = lttprCount;
			message.reply = kDpAuxNativeReplyAck;
			message.transferred = 1;
			++fReadCount;
			return 0;
		}
		if (message.request != kDpAuxNativeRead || message.buffer == nullptr
			|| message.address + message.size > sizeof(dpcd)
			|| message.address == fFailAddress) {
			message.reply = kDpAuxNativeReplyNack;
			return 0;
		}
		memcpy(message.buffer, dpcd + message.address, message.size);
		message.reply = kDpAuxNativeReplyAck;
		message.transferred = message.size;
		++fReadCount;
		return 0;
	}
	void DelayMicroseconds(uint32_t) {}

	uint8_t dpcd[0x3000];
	uint32_t fReadCount;
	uint32_t fFailAddress;
	uint8_t lttprCount;
	bool fNackLttprCount;
};

int
main()
{
	FakeCapabilityAux backend;
	DpAuxChannel aux(backend);
	backend.dpcd[kDpcdMainLinkChannelCoding] = kDpCapAnsi128b132b;
	backend.dpcd[kDpcdUhbrSupportedRates] = 0x07;
	backend.dpcd[kDpcdUhbrTrainingAuxInterval] = 0x80;
	backend.dpcd[kDpcdCableAttributesUpdatedByDprx] = 0x02 | (1 << 3);

	Dp21Capabilities capabilities = {};
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::Ok);
	assert(backend.fReadCount == 2);
	assert(capabilities.usableRates == (Uhbr10 | Uhbr20));
	assert(capabilities.trainingAuxInterval == 0x80);
	assert(capabilities.cableType == CableTypePassive);
	backend.lttprCount = 1;
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::UnsupportedTopology);
	backend.lttprCount = 0;
	backend.dpcd[kDpcdCableAttributesUpdatedByDprx] = 0x02 | (3 << 3);
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::UnsupportedTopology);
	backend.dpcd[kDpcdCableAttributesUpdatedByDprx] = 0x02 | (1 << 3);
	backend.fNackLttprCount = true;
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::Ok);
	backend.fNackLttprCount = false;


	backend.dpcd[kDpcdMainLinkChannelCoding] = 0x01;
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::Unsupported);
	assert(capabilities.usableRates == 0);

	backend.dpcd[kDpcdMainLinkChannelCoding] = kDpCapAnsi128b132b;
	backend.fFailAddress = kDpcdUhbrSupportedRates;
	assert(ReadDp21Capabilities(aux, Uhbr10 | Uhbr13_5 | Uhbr20,
		&capabilities) == Dp21CapabilityReadStatus::AuxError);
	assert(ReadDp21Capabilities(aux, Uhbr10, nullptr)
		== Dp21CapabilityReadStatus::InvalidArgument);

	return 0;
}
