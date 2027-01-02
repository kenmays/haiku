#include "../kernel/dcn401_hpo_dp_phy.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

class FakeHpoPhyBackend : public Dcn401HpoDpPhyBackend {
public:
	FakeHpoPhyBackend() : fMaxPreset(3), fPatternCalls(0), fFfeCalls(0), fEnableCalls(0), fDisableCalls(0),
		fLastInstance(0xff), fLastPattern(Dp21UhbrTrainingPattern::Disabled),
		fLastPreset(0xff)
	{
	}
	bool EnableHpoDpOutput(const Dcn401HpoDpPhyContext&,
		const Dp21UhbrLinkConfig&)
	{
		++fEnableCalls;
		return true;
	}
	bool DisableHpoDpOutput(const Dcn401HpoDpPhyContext&)
	{
		++fDisableCalls;
		return true;
	}
	bool SetHpoTrainingPattern(uint8_t instance,
		Dp21UhbrTrainingPattern pattern)
	{
		++fPatternCalls;
		fLastInstance = instance;
		fLastPattern = pattern;
		return true;
	}
	bool IsFfePresetSupported(uint8_t preset) const
	{
		return preset <= fMaxPreset;
	}
	bool ExecuteTransmitterControl(const Dcn401AtomBiosTransmitterControlRequest& request)
	{
		++fFfeCalls;
		fLastRequest = request;
		fLastPreset = request.ffePreset;
		return true;
	}

	uint8_t fMaxPreset;
	uint32_t fPatternCalls;
	uint32_t fFfeCalls;
	uint32_t fEnableCalls;
	uint32_t fDisableCalls;
	uint8_t fLastInstance;
	Dp21UhbrTrainingPattern fLastPattern;
	uint8_t fLastPreset;
	Dcn401AtomBiosTransmitterControlRequest fLastRequest;
};

int
main()
{
	Dcn401HpoDpPhyContext context = {};
	context.hpoEncoderInstance = 2;
	context.hpoEngineId = kDcn401HpoDpEngineIdBase + 2;
	context.connectorObjectId = 0x3101;
	context.encoderObjectId = 0x211e;
	context.transmitterIndex = 0;
	context.hpdSource = 1;
	context.laneCount = 4;
	context.pixelClockKHz = 1000000;

	Dcn401ConnectorRoute connectorRoute = {};
	connectorRoute.connectorObjectId = 0x3101;
	connectorRoute.encoderObjectId = 0x211e;
	connectorRoute.transmitterIndex = 0;
	connectorRoute.auxChannel = 3;
	connectorRoute.hpdSource = 1;
	Dp21UhbrLinkConfig linkConfig = {
		Dp21UhbrLinkRate::Uhbr10, 4, true, false
	};
	Dcn401HpoDpPhyContext builtContext = {};
	assert(BuildDcn401HpoDpPhyContext(connectorRoute, 2, kDcn401HpoDpEngineIdBase + 2, linkConfig,
		&builtContext));
	assert(builtContext.hpoEncoderInstance == 2);
	assert(builtContext.hpoEngineId == kDcn401HpoDpEngineIdBase + 2);
	assert(builtContext.connectorObjectId == 0x3101);
	assert(builtContext.encoderObjectId == 0x211e);
	assert(builtContext.transmitterIndex == 0);
	assert(builtContext.hpdSource == 1);
	assert(!BuildDcn401HpoDpPhyContext(connectorRoute, 4, kDcn401HpoDpEngineIdBase + 2, linkConfig,
		&builtContext));
	assert(!BuildDcn401HpoDpPhyContext(connectorRoute, 2,
		kDcn401HpoDpEngineIdBase + 1, linkConfig, &builtContext));

	FakeHpoPhyBackend backend;
	Dcn401HpoDpSourcePhyOps source(backend, context);
	assert(source.IsValid());
	assert(source.ConfigureLink(linkConfig));
	assert(backend.fEnableCalls == 1);
	assert(source.DisableLink());
	assert(backend.fDisableCalls == 1);
	assert(source.SetTrainingPattern(Dp21UhbrTrainingPattern::Tps1));
	assert(backend.fLastInstance == 2);
	assert(backend.fLastPattern == Dp21UhbrTrainingPattern::Tps1);
	assert(source.SetTrainingPattern(Dp21UhbrTrainingPattern::Tps2Cds));
	assert(backend.fLastPattern == Dp21UhbrTrainingPattern::Tps2);
	assert(source.SetTrainingPattern(Dp21UhbrTrainingPattern::Disabled));

	assert(source.IsLaneFfePresetSupported(0, 3));
	assert(!source.IsLaneFfePresetSupported(0, 4));
	assert(!source.IsLaneFfePresetSupported(4, 1));

	const uint8_t samePreset[kDp21LaneCountMax] = {2, 2, 2, 2};
	assert(source.SetLaneFfePresets(samePreset, 4));
	assert(backend.fFfeCalls == 1);
	assert(backend.fLastPreset == 2);
	assert(backend.fLastRequest.hpoEngineId == kDcn401HpoDpEngineIdBase + 2);
	assert(backend.fLastRequest.connectorObjectId == 0x3101);
	assert(backend.fLastRequest.encoderObjectId == 0x211e);
	assert(backend.fLastRequest.hpdSource == 1);
	assert(backend.fLastRequest.pixelClockKHz == 1000000);
	assert(backend.fLastRequest.action
		== Dcn401AtomBiosTransmitterAction::SetVoltageAndPreemphasis);
	assert(backend.fLastRequest.signal == Dcn401AtomBiosSignal::DisplayPortMst);
	assert(backend.fLastRequest.transmitterIndex == 0);
	assert(backend.fLastRequest.laneCount == 4);
	Dcn401AtomBiosTransmitterControlRequest invalidRequest = {};
	assert(!BuildDcn401AtomBiosTransmitterControlRequest(context, 16, &invalidRequest));


	const uint8_t unequalPresets[kDp21LaneCountMax] = {1, 2, 1, 1};
	assert(!source.SetLaneFfePresets(unequalPresets, 4));
	assert(backend.fFfeCalls == 1);

	Dcn401HpoDpPhyContext invalidContext = context;
	invalidContext.hpoEncoderInstance = 4;
	Dcn401HpoDpPhyContext mismatchedEngine = context;
	mismatchedEngine.hpoEngineId--;
	Dcn401HpoDpSourcePhyOps mismatchedSource(backend, mismatchedEngine);
	assert(!mismatchedSource.IsValid());
	Dcn401HpoDpSourcePhyOps invalidSource(backend, invalidContext);
	assert(!invalidSource.IsValid());
	assert(!invalidSource.SetTrainingPattern(Dp21UhbrTrainingPattern::Tps1));

	return 0;
}
