#include "../kernel/psp_dma_layout.h"

#include <cassert>
#include <cstdint>
#include <limits>

using namespace amd::rdna4;

int main()
{
	PspDmaLayout layout{};
	assert(CalculatePspDmaLayout(0x12000000, 0x200000, 0x100000,
		&layout));
	assert(layout.alignedBusAddress == 0x12000000);
	assert(layout.offset == 0);
	assert(layout.addressInMiB == 0x120);

	assert(CalculatePspDmaLayout(0x12001000, 0x200000, 0x100000,
		&layout));
	assert(layout.alignedBusAddress == 0x12100000);
	assert(layout.offset == 0xff000);
	assert(layout.addressInMiB == 0x121);

	assert(!CalculatePspDmaLayout(0, 0x200000, 0x100000, &layout));
	assert(!CalculatePspDmaLayout(0x100000, 0, 0x100000, &layout));
	assert(!CalculatePspDmaLayout(0x100000, 0x100000, 0x200000, &layout));
	assert(!CalculatePspDmaLayout(0x12001000, 0x100000, 0x100000,
		&layout));
	assert(!CalculatePspDmaLayout(std::numeric_limits<uint64_t>::max()
		- 0x7ffff, 0x200000, 0x100000, &layout));
	assert(!CalculatePspDmaLayout(0x10000000000000ULL, 0x200000,
		0x100000, &layout));
	assert(!CalculatePspDmaLayout(0x12000000, 0x200000, 0x100000,
		nullptr));
	return 0;
}
