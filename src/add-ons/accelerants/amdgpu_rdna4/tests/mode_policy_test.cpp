#include "../display/mode_policy.h"

#include <assert.h>

using namespace amdgpu_rdna4;

int
main()
{
	EdidInfo edid = {};
	edid.detailedTimingCount = 3;

	EdidDetailedTiming& low = edid.detailedTimings[0];
	low.pixelClockKHz = 74250;
	low.horizontalActive = 1280;
	low.horizontalBlanking = 370;
	low.verticalActive = 720;
	low.verticalBlanking = 30;

	EdidDetailedTiming& preferred = edid.detailedTimings[1];
	preferred.pixelClockKHz = 148500;
	preferred.horizontalActive = 1920;
	preferred.horizontalBlanking = 280;
	preferred.verticalActive = 1080;
	preferred.verticalBlanking = 45;
	preferred.preferred = true;

	EdidDetailedTiming& interlaced = edid.detailedTimings[2];
	interlaced.pixelClockKHz = 74250;
	interlaced.horizontalActive = 1920;
	interlaced.horizontalBlanking = 280;
	interlaced.verticalActive = 1080;
	interlaced.verticalBlanking = 45;
	interlaced.interlaced = true;

	DisplayModeConstraints constraints = {};
	constraints.maxPixelClockKHz = 200000;
	constraints.maxHorizontalActive = 1920;
	constraints.maxVerticalActive = 1080;
	constraints.allowInterlaced = false;

	DisplayModeList modes = {};
	assert(SelectDisplayModes(edid, constraints, &modes)
		== ModePolicyStatus::Ok);
	assert(modes.count == 2);
	assert(modes.modes[0].timing.preferred);
	assert(modes.modes[0].timing.horizontalActive == 1920);
	assert(modes.modes[1].timing.horizontalActive == 1280);
	assert(modes.modes[0].refreshMilliHz > 59000
		&& modes.modes[0].refreshMilliHz < 61000);

	constraints.maxPixelClockKHz = 70000;
	assert(SelectDisplayModes(edid, constraints, &modes)
		== ModePolicyStatus::NoUsableModes);
	assert(SelectDisplayModes(edid, constraints, nullptr)
		== ModePolicyStatus::InvalidArgument);

	return 0;
}
