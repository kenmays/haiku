#include "../display/dp21/dp21_training.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

int
main()
{
	uint8_t raw[kDp21LinkStatusSize] = {};
	// Four lanes: symbol lock on all lanes, channel EQ on all lanes.
	raw[0] = 0x66;
	raw[1] = 0x66;
	raw[2] = (1 << 2) | (1 << 3);
	raw[4] = 0x21;
	raw[5] = 0x43;

	Dp21TrainingStatus status = {};
	assert(DecodeDp21TrainingStatus(raw, 4, &status)
		== Dp21TrainingStatusCode::Ok);
	assert(IsDp21UhbrClockRecoveryComplete(status, 4));
	assert(IsDp21UhbrChannelEqualizationComplete(status, 4));
	assert(IsDp21UhbrCdsComplete(status, 4));
	assert(status.requestedFfePreset[0] == 1);
	assert(status.requestedFfePreset[1] == 2);
	assert(status.requestedFfePreset[2] == 3);
	assert(status.requestedFfePreset[3] == 4);

	status.cdsInterlaneAlignDone = false;
	assert(!IsDp21UhbrCdsComplete(status, 4));
	status.eqInterlaneAlignDone = false;
	assert(!IsDp21UhbrChannelEqualizationComplete(status, 4));

	raw[2] |= 1 << 4;
	assert(DecodeDp21TrainingStatus(raw, 4, &status)
		== Dp21TrainingStatusCode::LinkTrainingFailed);
	assert(DecodeDp21TrainingStatus(raw, 3, &status)
		== Dp21TrainingStatusCode::InvalidArgument);

	assert(DecodeDp21TrainingAuxIntervalUs(0x00) == 400);
	assert(DecodeDp21TrainingAuxIntervalUs(0x01) == 4000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x80) == 1000);
	assert(DecodeDp21TrainingAuxIntervalUs(0x82) == 3000);
	return 0;
}
