#include "haiku_format.h"

namespace amdgpu_rdna4 {

bool
PixelFormatForHaikuColorSpace(uint32_t colorSpace, PixelFormat* format)
{
	if (format == nullptr)
		return false;

	switch (colorSpace) {
		case kHaikuRgb32:
			*format = PixelFormat::BGRA8888Opaque;
			return true;
		case kHaikuRgba32:
			*format = PixelFormat::BGRA8888;
			return true;
		default:
			return false;
	}
}

} // namespace amdgpu_rdna4
