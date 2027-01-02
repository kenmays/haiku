#include "../renderer/cpu_renderer.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

using namespace amdgpu_rdna4;

static Color
Get(const Surface& surface, uint32_t x, uint32_t y)
{
	const uint8_t* p = surface.bits + (size_t)y * surface.bytesPerRow + x * 4;
	if (surface.format == PixelFormat::RGBA8888)
		return {p[0], p[1], p[2], p[3]};
	return {p[2], p[1], p[0],
		surface.format == PixelFormat::BGRA8888Opaque ? (uint8_t)255 : p[3]};
}

int
main()
{
	uint8_t pixels[4 * 4 * 4] = {};
	Surface surface = {pixels, 4, 4, 16, sizeof(pixels), PixelFormat::RGBA8888};
	assert(ValidateSurface(surface) == RenderStatus::Ok);

	assert(FillRect(surface, {-1, -1, 3, 3}, {10, 20, 30, 255})
		== RenderStatus::Ok);
	assert(Get(surface, 0, 0).red == 10);
	assert(Get(surface, 2, 2).blue == 30);
	assert(Get(surface, 3, 3).alpha == 0);

	assert(InvertRect(surface, {0, 0, 1, 1}) == RenderStatus::Ok);
	assert(Get(surface, 0, 0).red == 245);
	assert(Get(surface, 0, 0).alpha == 255);

	// Overlapping same-surface copy must behave like memmove in 2D.
	assert(FillRect(surface, {0, 0, 4, 1}, {1, 2, 3, 255})
		== RenderStatus::Ok);
	assert(CopyRect(surface, 1, 0, surface, {0, 0, 3, 1})
		== RenderStatus::Ok);
	assert(Get(surface, 1, 0).red == 1);
	assert(Get(surface, 3, 0).red == 1);
	assert(FillRect(surface, {0, 0, 4, 4}, {9, 8, 7, 255})
		== RenderStatus::Ok);
	assert(CopyRect(surface, 0, 1, surface, {0, 0, 4, 3})
		== RenderStatus::Ok);
	assert(Get(surface, 0, 1).red == 9);
	assert(Get(surface, 3, 3).red == 9);
	assert(FillRect(surface, {0, 0, 1, 1},
		{0, 0, 0, 0}) == RenderStatus::Ok);
	assert(CopyRect(surface, 0, 0, surface,
		{INT64_MIN, 0, 2, 2}) == RenderStatus::Ok);

	uint8_t sourcePixels[4] = {255, 0, 0, 128};
	uint8_t destinationPixels[4] = {0, 0, 255, 255};
	Surface source = {sourcePixels, 1, 1, 4, sizeof(sourcePixels), PixelFormat::RGBA8888};
	Surface destination = {destinationPixels, 1, 1, 4, sizeof(destinationPixels),
		PixelFormat::RGBA8888};
	assert(BlendRect(destination, 0, 0, source, {0, 0, 1, 1}, 255)
		== RenderStatus::Ok);
	Color blended = Get(destination, 0, 0);
	assert(blended.red >= 127 && blended.red <= 129);
	assert(blended.blue >= 126 && blended.blue <= 128);
	assert(blended.alpha == 255);
	assert(BlendRect(destination, 0, 0, source, {0, 0, 1, 1}, 0)
		== RenderStatus::Ok);
	assert(BlendRect(surface, 1, 0, surface, {0, 0, 2, 1}, 255)
		== RenderStatus::InvalidArgument);

	uint8_t bgraPixels[4] = {0, 0, 255, 255};
	Surface bgra = {bgraPixels, 1, 1, 4, sizeof(bgraPixels), PixelFormat::BGRA8888};
	assert(FillRect(bgra, {0, 0, 1, 1}, {20, 40, 60, 80})
		== RenderStatus::Ok);
	assert(bgraPixels[0] == 60 && bgraPixels[1] == 40
		&& bgraPixels[2] == 20 && bgraPixels[3] == 80);

	uint8_t opaquePixels[4] = {255, 0, 0, 0};
	Surface opaque = {opaquePixels, 1, 1, 4, sizeof(opaquePixels),
		PixelFormat::BGRA8888Opaque};
	assert(BlendRect(opaque, 0, 0, source, {0, 0, 1, 1}, 255)
		== RenderStatus::Ok);
	Color opaqueBlend = Get(opaque, 0, 0);
	assert(opaqueBlend.alpha == 255 && opaquePixels[3] == 255);
	assert(opaqueBlend.red >= 127 && opaqueBlend.red <= 129);
	assert(opaqueBlend.blue >= 126 && opaqueBlend.blue <= 128);

	// Copy clips against both source and destination bounds.
	uint8_t copyPixels[16] = {};
	Surface copy = {copyPixels, 2, 2, 8, sizeof(copyPixels), PixelFormat::RGBA8888};
	assert(FillRect(surface, {0, 0, 2, 2}, {7, 8, 9, 255})
		== RenderStatus::Ok);
	assert(CopyRect(copy, -1, -1, surface, {0, 0, 2, 2})
		== RenderStatus::Ok);
	assert(Get(copy, 0, 0).red == 7);

	Surface invalid = {pixels, 4, 4, 8, sizeof(pixels), PixelFormat::RGBA8888};
	assert(ValidateSurface(invalid) == RenderStatus::InvalidArgument);
	assert(FillRect(invalid, {0, 0, 1, 1}, {0, 0, 0, 0})
		== RenderStatus::InvalidArgument);
	Surface undersized = {pixels, 4, 4, 16, sizeof(pixels) - 1,
		PixelFormat::RGBA8888};
	assert(ValidateSurface(undersized) == RenderStatus::InvalidArgument);
	return 0;
}
