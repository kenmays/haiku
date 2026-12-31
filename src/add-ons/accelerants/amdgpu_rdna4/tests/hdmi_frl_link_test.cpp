#include "../display/hdmi/frl_link.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	uint64_t capacity = 0;
	FrlConfig config = {};

	assert(GetFrlLineCodedCapacity({3, 3}, &capacity));
	assert(capacity == 8000000000ULL);

	assert(GetFrlLineCodedCapacity({4, 12}, &capacity));
	assert(capacity == 42666666666ULL);

	assert(!GetFrlLineCodedCapacity({2, 12}, &capacity));
	assert(!GetFrlLineCodedCapacity({4, 16}, &capacity));
	assert(!GetFrlLineCodedCapacity({4, 12}, nullptr));

	const FrlCapabilities source = {4, 12, true};
	const FrlCapabilities sink = {4, 10, true};

	// 20 Gbit/s of pre-budgeted payload fits the first candidate
	// whose line-coded capacity is sufficient: 4 lanes at 6 Gbit/s.
	assert(SelectFrlConfig(source, sink, 20000000000ULL, &config)
		== FrlStatus::Ok);
	assert(config.laneCount == 4);
	assert(config.laneRateGbps == 6);

	// Sink limit must cap the selected link even if the source is faster.
	assert(SelectFrlConfig(source, {3, 6, true},
		7000000000ULL, &config) == FrlStatus::Ok);
	assert(config.laneCount == 3);
	assert(config.laneRateGbps == 3);

	assert(SelectFrlConfig(source, sink, 0, &config)
		== FrlStatus::InvalidArgument);
	assert(SelectFrlConfig({4, 12, false}, sink,
		1000000000ULL, &config) == FrlStatus::Unsupported);
	assert(SelectFrlConfig(source, sink, 50000000000ULL, &config)
		== FrlStatus::InsufficientBandwidth);

	return 0;
}
