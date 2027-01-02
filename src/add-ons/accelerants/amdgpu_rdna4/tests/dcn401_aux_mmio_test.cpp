#include "../display/dp21/dcn401_aux_mmio.h"
#include "../display/dp21/dcn401_aux_backend.h"
#include "../display/dp21/dp_aux.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeDcn401AuxRegisterIo : public Dcn401AuxRegisterIo {
public:
	explicit FakeDcn401AuxRegisterIo(const Dcn401AuxRegisterMap& map)
		:
		fMap(map),
		fLocked(false),
		fAutoComplete(true),
		fReplyCode(0),
		fRxCount(0),
		fRxIndex(0),
		fTxCount(0),
		fDelayTotal(0),
		fUnlockCount(0),
		fResetCount(0)
	{
		memset(fRegisters, 0, sizeof(fRegisters));
		memset(fTxFifo, 0, sizeof(fTxFifo));
		memset(fRxFifo, 0, sizeof(fRxFifo));
	}

	bool Lock()
	{
		if (fLocked)
			return false;
		fLocked = true;
		return true;
	}

	void Unlock()
	{
		fLocked = false;
		++fUnlockCount;
	}

	bool Read32(uint32_t baseIndex, uint32_t registerIndex, uint32_t* value)
	{
		if (baseIndex != fMap.baseIndex || value == nullptr)
			return false;
		if (registerIndex == fMap.auxSwData
			&& (fRegisters[registerIndex] & 1) != 0) {
			const uint8_t byte = fRxIndex < fRxCount
				? fRxFifo[fRxIndex++] : 0;
			*value = (uint32_t)byte << 8;
			return true;
		}
		*value = fRegisters[registerIndex];
		return true;
	}

	bool Write32(uint32_t baseIndex, uint32_t registerIndex, uint32_t value)
	{
		if (baseIndex != fMap.baseIndex)
			return false;

		if (registerIndex == fMap.auxControl) {
			if ((value & 0x10) != 0) {
				value |= 0x20;
				++fResetCount;
			} else {
				value &= ~0x20U;
			}
			fRegisters[registerIndex] = value;
			return true;
		}

		if (registerIndex == fMap.auxArbControl) {
			// Model the hardware ownership transition caused by the
			// software-done handshake. The request bit remains set.
			if ((value & 0x20000) != 0)
				value &= ~(0x0cU | 0x20000U);
			else if ((value & 0x10000) != 0)
				value = (value & ~0x0cU) | 0x04U;
			fRegisters[registerIndex] = value;
			return true;
		}

		if (registerIndex == fMap.auxInterruptControl) {
			fRegisters[registerIndex] = value;
			if ((value & 0x02) != 0)
				fRegisters[fMap.auxSwStatus] &= ~1U;
			return true;
		}

		if (registerIndex == fMap.auxSwData) {
			fRegisters[registerIndex] = value;
			if ((value & 1) == 0) {
				if ((value & 0x80000000U) != 0)
					fTxCount = 0;
				if (fTxCount < sizeof(fTxFifo))
					fTxFifo[fTxCount++] = (uint8_t)((value >> 8) & 0xff);
			}
			return true;
		}

		if (registerIndex == fMap.auxSwControl) {
			// AUX_SW_GO is self-clearing after the engine accepts a request.
			fRegisters[registerIndex] = value & ~1U;
			if ((value & 1) != 0 && fAutoComplete) {
				if (fReplyCode == 0) {
					for (int32_t i = fRxCount; i > 0; --i)
						fRxFifo[i] = fRxFifo[i - 1];
					fRxFifo[0] = 0;
					++fRxCount;
				} else {
					fRxFifo[0] = (uint8_t)(fReplyCode << 4);
					fRxCount = 1;
				}
				fRegisters[fMap.auxSwStatus] = 1
					| ((uint32_t)fRxCount << 24);
				fRxIndex = 0;
			}
			return true;
		}

		fRegisters[registerIndex] = value;
		return true;
	}

	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }

	const Dcn401AuxRegisterMap& fMap;
	bool fLocked;
	bool fAutoComplete;
	uint8_t fReplyCode;
	uint8_t fRxCount;
	uint8_t fRxIndex;
	uint8_t fTxCount;
	uint32_t fDelayTotal;
	uint32_t fUnlockCount;
	uint32_t fResetCount;
	uint32_t fRegisters[0x2000];
	uint8_t fTxFifo[64];
	uint8_t fRxFifo[16];
};


class FakeMmioPlatformOps : public Dcn401AuxMmioPlatformOps {
public:
	FakeMmioPlatformOps() : fLocked(false), fDelays(0) {}
	bool Lock() { if (fLocked) return false; fLocked = true; return true; }
	void Unlock() { fLocked = false; }
	void DelayMicroseconds(uint32_t delay) { fDelays += delay; }
	bool fLocked;
	uint32_t fDelays;
};

static void
TestMmioWindow()
{
	const uint32_t* offsets = nullptr;
	size_t offsetCount = 0;
	assert(Dcn401Navi48RegisterOffsets(&offsets, &offsetCount));
	assert(offsets != nullptr && offsetCount == 3);
	assert(offsets[2] == 0x34c0);
	uint32_t words[20000] = {};
	FakeMmioPlatformOps ops;
	Dcn401AuxMmioWindow window((volatile uint8_t*)words, sizeof(words),
		offsets, offsetCount, ops);

	const size_t byteOffset = (size_t)(offsets[2] + 0x16b2) * 4;
	words[byteOffset / 4] = 0x12345678;
	uint32_t value = 0;
	assert(window.Read32(2, 0x16b2, &value));
	assert(value == 0x12345678);
	assert(window.Write32(2, 0x16b2, 0xaabbccdd));
	assert(words[byteOffset / 4] == 0xaabbccdd);

	assert(!window.Read32(3, 0x16b2, &value));
	assert(!window.Write32(2, 0xffffffff, 0));
	uint8_t unaligned[sizeof(words) + 1] = {};
	Dcn401AuxMmioWindow unalignedWindow(unaligned + 1,
		sizeof(unaligned) - 1, offsets, offsetCount, ops);
	assert(!unalignedWindow.Read32(2, 0x16b2, &value));
	assert(window.Lock());
	assert(!window.Lock());
	window.DelayMicroseconds(17);
	assert(ops.fDelays == 17);
	window.Unlock();
	assert(!ops.fLocked);
}

int
main()
{
	TestMmioWindow();

	const Dcn401AuxRegisterMap map = Dcn401Navi48Aux0RegisterMap();
	assert(map.baseIndex == 2);
	assert(map.auxControl == 0x16b2);
	assert(map.auxSwData == 0x16b8);

	const uint32_t expectedControl[] = {0x16b2, 0x16ce, 0x16ea, 0x1706};
	const uint32_t expectedSwControl[] = {0x16b3, 0x16cf, 0x16eb, 0x1707};
	const uint32_t expectedArb[] = {0x16b4, 0x16d0, 0x16ec, 0x1708};
	const uint32_t expectedSwData[] = {0x16b8, 0x16d4, 0x16f0, 0x170c};
	for (uint8_t instance = 0; instance < 4; ++instance) {
		Dcn401AuxRegisterMap instanceMap = {};
		assert(Dcn401Navi48AuxRegisterMap(instance, &instanceMap));
		assert(instanceMap.baseIndex == 2);
		assert(instanceMap.auxControl == expectedControl[instance]);
		assert(instanceMap.auxSwControl == expectedSwControl[instance]);
		assert(instanceMap.auxArbControl == expectedArb[instance]);
		assert(instanceMap.auxSwData == expectedSwData[instance]);
		assert(instanceMap.auxResetMask == 0x10);
	}
	assert(!Dcn401Navi48AuxRegisterMap(4, nullptr));
	Dcn401AuxRegisterMap invalidMap = {};
	assert(!Dcn401Navi48AuxRegisterMap(4, &invalidMap));

	FakeDcn401AuxRegisterIo io(map);
	Dcn401AuxMmioHardware hardware(io, map, 8, 1);
	const uint8_t tx[] = {0x11, 0x22};
	assert(hardware.Submit(kDpAuxNativeWrite, 0x12345, tx, 2)
		== Dcn401AuxIoStatus::Ok);
	assert(io.fTxCount == 6);
	assert(io.fTxFifo[0] == 0x09);
	assert(io.fTxFifo[1] == 0x23);
	assert(io.fTxFifo[2] == 0x45);
	assert(io.fTxFifo[3] == 0x01);
	assert(io.fTxFifo[4] == 0x11 && io.fTxFifo[5] == 0x22);
	uint32_t swControl = io.fRegisters[map.auxSwControl];
	assert(((swControl & 0x001f0000) >> 16) == 6);

	Dcn401AuxResult result = {};
	assert(hardware.Poll(result) == Dcn401AuxPollStatus::Complete);
	assert(result.reply == kDpAuxNativeReplyAck);
	assert(result.transferred == 0);
	assert(!io.fLocked);

	io.fRxFifo[0] = 0xaa;
	io.fRxFifo[1] = 0x55;
	io.fRxCount = 2;
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Ok);
	assert(hardware.Poll(result) == Dcn401AuxPollStatus::Complete);
	assert(result.reply == kDpAuxNativeReplyAck);
	assert(result.transferred == 2);
	assert(result.data[0] == 0xaa && result.data[1] == 0x55);

	io.fReplyCode = kDpAuxNativeReplyNack;
	io.fRxCount = 0;
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Ok);
	assert(hardware.Poll(result) == Dcn401AuxPollStatus::Complete);
	assert(result.reply == kDpAuxNativeReplyNack);
	assert(result.transferred == 0);
	io.fReplyCode = 0;

	io.fAutoComplete = false;
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Ok);
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Busy);
	assert(hardware.Poll(result) == Dcn401AuxPollStatus::Pending);
	hardware.AbortAndReset();
	assert(!io.fLocked);
	assert(io.fResetCount >= 2);

	io.fAutoComplete = true;
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Ok);
	io.fRegisters[map.auxSwStatus] |= 0x00000200; // HPD disconnected.
	assert(hardware.Poll(result) == Dcn401AuxPollStatus::Error);
	assert(io.fLocked);
	const uint32_t resetsBeforeErrorCleanup = io.fResetCount;
	hardware.AbortAndReset();
	assert(!io.fLocked && io.fResetCount > resetsBeforeErrorCleanup);

	io.fRegisters[map.auxArbControl] = 0x08; // DMCU owns AUX.
	assert(hardware.Submit(kDpAuxNativeRead, 0x200, nullptr, 2)
		== Dcn401AuxIoStatus::Busy);
	assert(!io.fLocked);

	assert(hardware.Submit(0x0a, 0, nullptr, 0)
		== Dcn401AuxIoStatus::Error);

	// Exercise the complete protocol -> transaction adapter -> register
	// engine stack, not just each layer independently.
	// The preceding negative test deliberately left DMCU ownership asserted.
	io.fRegisters[map.auxArbControl] = 0;
	io.fRegisters[map.auxSwStatus] = 0;
	io.fReplyCode = 0;
	io.fAutoComplete = true;
	io.fRxFifo[0] = 0x9a;
	io.fRxFifo[1] = 0xbc;
	io.fRxCount = 2;
	io.fRxIndex = 0;
	Dcn401AuxBackend transactionBackend(hardware, 8, 1);
	DpAuxChannel aux(transactionBackend);
	uint8_t dpcdBytes[2] = {};
	assert(aux.NativeRead(0x00020, dpcdBytes, sizeof(dpcdBytes))
		== DpAuxStatus::Ok);
	assert(dpcdBytes[0] == 0x9a && dpcdBytes[1] == 0xbc);
	assert(!io.fLocked);

	return 0;
}
