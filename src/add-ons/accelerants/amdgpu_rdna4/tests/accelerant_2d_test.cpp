#include "../renderer/accelerant_2d.h"

#include <assert.h>
#include <string.h>

using namespace amdgpu_rdna4;

static Color
Get(const Surface& surface, uint32_t x, uint32_t y)
{
	const uint8_t* p = surface.bits + (size_t)y * surface.bytesPerRow + x * 4;
	return {p[2], p[1], p[0], 255};
}

int
main()
{
	uint8_t pixels[4 * 4 * 4] = {};
	Surface surface = {pixels, 4, 4, 16, sizeof(pixels), PixelFormat::BGRA8888Opaque};

	Rdna4FillRectParams fill = {1, 1, 2, 2};
	assert(FillRectangleList(surface, 0x00ff0000, &fill, 1)
		== RenderStatus::Ok);
	assert(Get(surface, 1, 1).red == 255);
	assert(Get(surface, 2, 2).red == 255);
	assert(Get(surface, 3, 2).red == 0);

	assert(InvertRectangleList(surface, &fill, 1) == RenderStatus::Ok);
	assert(Get(surface, 1, 1).red == 0);
	assert(Get(surface, 1, 1).green == 255);

	// Haiku blit width/height are stored as count minus one.
	Rdna4BlitParams blit = {1, 1, 0, 0, 1, 1};
	assert(ScreenToScreenBlitList(surface, &blit, 1) == RenderStatus::Ok);
	assert(Get(surface, 0, 0).green == 255);
	assert(Get(surface, 1, 1).green == 255);

	const uint16_t spans[] = {3, 0, 1, 0, 2, 3};
	assert(FillSpanList(surface, 0x000000ff, spans, 2)
		== RenderStatus::Ok);
	assert(Get(surface, 0, 3).blue == 255);
	assert(Get(surface, 1, 3).blue == 255);
	assert(Get(surface, 2, 0).blue == 255);
	assert(Get(surface, 3, 0).blue == 255);

	// Overlapping transparent blit must not overwrite unread source pixels.
	uint8_t overlapPixels[16] = {
		0, 0, 255, 255, 255, 0, 0, 255,
		0, 255, 0, 255, 0, 0, 0, 255
	};
	Surface overlap = {overlapPixels, 4, 1, 16, sizeof(overlapPixels),
		PixelFormat::BGRA8888Opaque};
	Rdna4BlitParams transparentBlit = {0, 0, 1, 0, 2, 0};
	assert(TransparentBlitList(overlap, 0x000000ff,
		&transparentBlit, 1) == RenderStatus::Ok);
	assert(Get(overlap, 1, 0).red == 255);
	assert(Get(overlap, 2, 0).green == 255);
	assert(Get(overlap, 3, 0).green == 255);

	assert(FillRectangleList(surface, 0, nullptr, 1)
		== RenderStatus::InvalidArgument);
	const Rdna4FillRectParams invalid = {2, 2, 1, 1};
	assert(FillRectangleList(surface, 0, &invalid, 1)
		== RenderStatus::InvalidArgument);
	assert(ScreenToScreenBlitList(surface, nullptr, 1)
		== RenderStatus::InvalidArgument);
	assert(FillSpanList(surface, 0, spans, UINT32_MAX / 3 + 1)
		== RenderStatus::InvalidArgument);
	return 0;
}
