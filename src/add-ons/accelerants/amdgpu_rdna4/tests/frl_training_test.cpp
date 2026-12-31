#include "../display/hdmi/frl_training.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

class FakeScdcTransport : public ScdcTransport {
public:
	FakeScdcTransport()
		:
		fWriteCount(0),
		fUpdateIndex(0),
		fUpdateCount(0),
		fSinkVersion(1),
		fFltReady(true),
		fFailReads(false),
		fRate(0),
		fFfe(0)
	{
		memset(fUpdates, 0, sizeof(fUpdates));
	}

	int32_t Read(uint8_t, uint8_t reg, uint8_t* buffer, size_t size)
	{
		if (fFailReads)
			return -1;
		if (reg == kScdcSinkVersion && size == 1) {
			buffer[0] = fSinkVersion;
			return 1;
		}
		if (reg == kScdcStatusFlags0 && size == 3) {
			buffer[0] = fFltReady ? kScdcFltReady : 0;
			buffer[1] = fUpdates[fUpdateIndex][0];
			buffer[2] = fUpdates[fUpdateIndex][1];
			return 3;
		}
		if (reg == kScdcUpdate0 && size == 1) {
			buffer[0] = fUpdateIndex < fUpdateCount
				? kScdcUpdateFltUpdate : 0;
			return 1;
		}
		if (reg == kScdcLtpRequest && size == 2) {
			buffer[0] = fUpdates[fUpdateIndex][0];
			buffer[1] = fUpdates[fUpdateIndex][1];
			return 2;
		}
		memset(buffer, 0, size);
		return (int32_t)size;
	}

	int32_t Write(uint8_t, uint8_t reg, const uint8_t* buffer, size_t size)
	{
		++fWriteCount;
		if (reg == kScdcConfig1 && size == 1) {
			fRate = buffer[0] & kScdcFrlRateMask;
			fFfe = buffer[0] >> 4;
		}
		if (reg == kScdcUpdate0 && size == 1
			&& (buffer[0] & kScdcUpdateFltUpdate) != 0) {
			if (fUpdateIndex < fUpdateCount)
				++fUpdateIndex;
		}
		return (int32_t)size;
	}

	uint32_t fWriteCount;
	uint8_t fUpdateIndex;
	uint8_t fUpdateCount;
	uint8_t fSinkVersion;
	bool fFltReady;
	bool fFailReads;
	uint8_t fRate;
	uint8_t fFfe;
	uint8_t fUpdates[8][2];
};

class FakeFrlPhy : public FrlTrainingPhyOps {
public:
	FakeFrlPhy()
		:
		fFfeLevel(0),
		fPatternCount(0),
		fDelayTotal(0),
		fFailPatterns(false),
		fDisabled(false)
	{
		memset(fPatterns, 0, sizeof(fPatterns));
	}

	bool SetTrainingPatterns(const uint8_t patterns[4])
	{
		if (fFailPatterns)
			return false;
		memcpy(fPatterns[fPatternCount++], patterns, 4);
		return true;
	}

	bool SetFfeLevel(uint8_t level)
	{
		fFfeLevel = level;
		return true;
	}

	void DisableTrainingPatterns() { fDisabled = true; }
	void DelayMicroseconds(uint32_t delay) { fDelayTotal += delay; }

	uint8_t fFfeLevel;
	uint8_t fPatternCount;
	uint32_t fDelayTotal;
	bool fFailPatterns;
	bool fDisabled;
	uint8_t fPatterns[8][4];
};

int
main()
{
	FakeScdcTransport transport;
	ScdcChannel scdc(transport);
	FakeFrlPhy phy;

	transport.fUpdateCount = 2;
	transport.fUpdates[0][0] = 0x11; // lanes 0/1 request pattern 1
	transport.fUpdates[0][1] = 0x11; // lanes 2/3 request pattern 1
	transport.fUpdates[1][0] = 0x00; // all lanes complete
	transport.fUpdates[1][1] = 0x00;
	assert(TrainHdmiFrlLink(scdc, phy, ScdcFrlRate::Rate6G4L,
		3, 3, 5, 2000) == FrlTrainingResult::Success);
	assert(transport.fRate == (uint8_t)ScdcFrlRate::Rate6G4L);
	assert(transport.fFfe == 3);
	assert(phy.fPatternCount == 1);
	assert(phy.fPatterns[0][0] == 0 && phy.fPatterns[0][1] == 0
		&& phy.fPatterns[0][2] == 0 && phy.fPatterns[0][3] == 0);
	assert(phy.fDisabled);

	FakeScdcTransport ffeTransport;
	ScdcChannel ffeScdc(ffeTransport);
	FakeFrlPhy ffePhy;
	ffeTransport.fUpdateCount = 3;
	ffeTransport.fUpdates[0][0] = 0x11;
	ffeTransport.fUpdates[0][1] = 0x11;
	ffeTransport.fUpdates[1][0] = 0xee; // request next FFE on lanes 0/1
	ffeTransport.fUpdates[1][1] = 0xee; // and lanes 2/3
	ffeTransport.fUpdates[2][0] = 0;
	ffeTransport.fUpdates[2][1] = 0;
	assert(TrainHdmiFrlLink(ffeScdc, ffePhy, ScdcFrlRate::Rate12G4L,
		3, 3, 6, 2000) == FrlTrainingResult::Success);
	assert(ffePhy.fFfeLevel == 1);
	assert(ffePhy.fPatternCount == 2);

	FakeScdcTransport lowerTransport;
	ScdcChannel lowerScdc(lowerTransport);
	FakeFrlPhy lowerPhy;
	lowerTransport.fUpdateCount = 1;
	lowerTransport.fUpdates[0][0] = 0x0f;
	assert(TrainHdmiFrlLink(lowerScdc, lowerPhy, ScdcFrlRate::Rate6G4L,
		3, 3, 3, 2000) == FrlTrainingResult::NeedsLowerRate);
	assert(lowerPhy.fDisabled);

	FakeScdcTransport timeoutTransport;
	ScdcChannel timeoutScdc(timeoutTransport);
	FakeFrlPhy timeoutPhy;
	timeoutTransport.fUpdateCount = 0;
	assert(TrainHdmiFrlLink(timeoutScdc, timeoutPhy, ScdcFrlRate::Rate6G4L,
		3, 2, 2, 2000) == FrlTrainingResult::UpdateTimeout);
	assert(timeoutPhy.fDisabled);

	FakeScdcTransport noReadyTransport;
	ScdcChannel noReadyScdc(noReadyTransport);
	FakeFrlPhy noReadyPhy;
	noReadyTransport.fFltReady = false;
	assert(TrainHdmiFrlLink(noReadyScdc, noReadyPhy, ScdcFrlRate::Rate6G4L,
		3, 2, 2, 2000) == FrlTrainingResult::SinkNotReady);

	FakeScdcTransport noSinkTransport;
	ScdcChannel noSinkScdc(noSinkTransport);
	FakeFrlPhy noSinkPhy;
	noSinkTransport.fSinkVersion = 0;
	assert(TrainHdmiFrlLink(noSinkScdc, noSinkPhy, ScdcFrlRate::Rate6G4L,
		3, 2, 2, 2000) == FrlTrainingResult::SinkNotSupported);

	FakeScdcTransport phyFailTransport;
	ScdcChannel phyFailScdc(phyFailTransport);
	FakeFrlPhy phyFail;
	phyFail.fFailPatterns = true;
	phyFailTransport.fUpdateCount = 1;
	phyFailTransport.fUpdates[0][0] = 0x11;
	phyFailTransport.fUpdates[0][1] = 0x11;
	assert(TrainHdmiFrlLink(phyFailScdc, phyFail, ScdcFrlRate::Rate6G4L,
		3, 2, 2, 2000) == FrlTrainingResult::PhyError);

	assert(TrainHdmiFrlLink(scdc, phy, ScdcFrlRate::Off,
		3, 2, 2, 2000) == FrlTrainingResult::InvalidArgument);
	return 0;
}
