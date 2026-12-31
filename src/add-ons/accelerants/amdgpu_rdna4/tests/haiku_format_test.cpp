#include "../renderer/haiku_format.h"

#include <assert.h>

using namespace amdgpu_rdna4;

int
main()
{
	PixelFormat format = PixelFormat::RGBA8888;
	assert(PixelFormatForHaikuColorSpace(kHaikuRgb32, &format));
	assert(format == PixelFormat::BGRA8888Opaque);
	assert(PixelFormatForHaikuColorSpace(kHaikuRgba32, &format));
	assert(format == PixelFormat::BGRA8888);
	assert(!PixelFormatForHaikuColorSpace(0x0003, &format));
	assert(!PixelFormatForHaikuColorSpace(kHaikuRgb32, nullptr));
	return 0;
}
