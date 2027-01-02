#include "cpu_renderer.h"

#include <string.h>

namespace amdgpu_rdna4 {

namespace {

struct ClippedRect {
	int64_t left;
	int64_t top;
	int64_t right;
	int64_t bottom;
};

static bool
IsSupported(PixelFormat format)
{
	return format == PixelFormat::RGBA8888
		|| format == PixelFormat::BGRA8888
		|| format == PixelFormat::BGRA8888Opaque;
}


static bool
ClipRect(const Surface& surface, Rect rect, ClippedRect* clipped)
{
	if (clipped == nullptr || rect.right <= rect.left
		|| rect.bottom <= rect.top) {
		return false;
	}

	clipped->left = rect.left < 0 ? 0 : rect.left;
	clipped->top = rect.top < 0 ? 0 : rect.top;
	clipped->right = rect.right > surface.width
		? surface.width : rect.right;
	clipped->bottom = rect.bottom > surface.height
		? surface.height : rect.bottom;
	return clipped->right > clipped->left
		&& clipped->bottom > clipped->top;
}


static bool
ClipCopy(const Surface& destination, int64_t destinationX,
	int64_t destinationY, const Surface& source, Rect sourceRect,
	ClippedRect* sourceClip, ClippedRect* destinationClip)
{
	if (sourceClip == nullptr || destinationClip == nullptr
		|| sourceRect.right <= sourceRect.left
		|| sourceRect.bottom <= sourceRect.top) {
		return false;
	}

	int64_t left = sourceRect.left;
	int64_t top = sourceRect.top;
	int64_t right = sourceRect.right;
	int64_t bottom = sourceRect.bottom;

	if (left < 0) {
		if (left == INT64_MIN || destinationX > INT64_MAX + left)
			return false;
		destinationX -= left;
		left = 0;
	}
	if (top < 0) {
		if (top == INT64_MIN || destinationY > INT64_MAX + top)
			return false;
		destinationY -= top;
		top = 0;
	}
	if (right > source.width)
		right = source.width;
	if (bottom > source.height)
		bottom = source.height;
	if (right <= left || bottom <= top)
		return false;

	if (destinationX < 0) {
		if (left > INT64_MAX + destinationX)
			return false;
		left -= destinationX;
		destinationX = 0;
	}
	if (destinationY < 0) {
		if (top > INT64_MAX + destinationY)
			return false;
		top -= destinationY;
		destinationY = 0;
	}

	int64_t width = right - left;
	int64_t height = bottom - top;
	if (destinationX >= destination.width || destinationY >= destination.height)
		return false;
	if (width > (int64_t)destination.width - destinationX)
		width = (int64_t)destination.width - destinationX;
	if (height > (int64_t)destination.height - destinationY)
		height = (int64_t)destination.height - destinationY;
	if (width <= 0 || height <= 0)
		return false;

	sourceClip->left = left;
	sourceClip->top = top;
	sourceClip->right = left + width;
	sourceClip->bottom = top + height;
	destinationClip->left = destinationX;
	destinationClip->top = destinationY;
	destinationClip->right = destinationX + width;
	destinationClip->bottom = destinationY + height;
	return true;
}


static uint8_t*
PixelAddress(const Surface& surface, uint32_t x, uint32_t y)
{
	return surface.bits + (size_t)y * surface.bytesPerRow + (size_t)x * 4;
}


static void
ReadPixel(const uint8_t* pixel, PixelFormat format, uint8_t& red,
	uint8_t& green, uint8_t& blue, uint8_t& alpha)
{
	if (format == PixelFormat::RGBA8888) {
		red = pixel[0];
		green = pixel[1];
		blue = pixel[2];
	} else {
		blue = pixel[0];
		green = pixel[1];
		red = pixel[2];
	}
	alpha = format == PixelFormat::BGRA8888Opaque
		? 255 : pixel[3];
}


static void
WritePixel(uint8_t* pixel, PixelFormat format, uint8_t red,
	uint8_t green, uint8_t blue, uint8_t alpha)
{
	if (format == PixelFormat::RGBA8888) {
		pixel[0] = red;
		pixel[1] = green;
		pixel[2] = blue;
	} else {
		pixel[0] = blue;
		pixel[1] = green;
		pixel[2] = red;
	}
	pixel[3] = format == PixelFormat::BGRA8888Opaque
		? 255 : alpha;
}


static uint32_t
Divide255(uint32_t value)
{
	return (value + 127) / 255;
}

} // anonymous namespace


RenderStatus
ValidateSurface(const Surface& surface)
{
	if (surface.bits == nullptr || surface.width == 0 || surface.height == 0)
		return RenderStatus::InvalidArgument;
	if (!IsSupported(surface.format))
		return RenderStatus::UnsupportedFormat;
	if ((uint64_t)surface.width * 4 > surface.bytesPerRow)
		return RenderStatus::InvalidArgument;
	if (surface.bytesPerRow > SIZE_MAX / surface.height)
		return RenderStatus::InvalidArgument;
	const size_t requiredSize = (size_t)(surface.height - 1)
		* surface.bytesPerRow + (size_t)surface.width * 4;
	if (surface.bitsSize < requiredSize)
		return RenderStatus::InvalidArgument;
	return RenderStatus::Ok;
}


RenderStatus
FillRect(Surface& destination, Rect rect, Color color)
{
	RenderStatus status = ValidateSurface(destination);
	if (status != RenderStatus::Ok)
		return status;

	ClippedRect clipped;
	if (!ClipRect(destination, rect, &clipped))
		return RenderStatus::Ok;

	for (int64_t y = clipped.top; y < clipped.bottom; ++y) {
		uint8_t* pixel = PixelAddress(destination, (uint32_t)clipped.left,
			(uint32_t)y);
		for (int64_t x = clipped.left; x < clipped.right; ++x) {
			WritePixel(pixel, destination.format, color.red, color.green,
				color.blue, color.alpha);
			pixel += 4;
		}
	}
	return RenderStatus::Ok;
}


RenderStatus
InvertRect(Surface& destination, Rect rect)
{
	RenderStatus status = ValidateSurface(destination);
	if (status != RenderStatus::Ok)
		return status;

	ClippedRect clipped;
	if (!ClipRect(destination, rect, &clipped))
		return RenderStatus::Ok;

	for (int64_t y = clipped.top; y < clipped.bottom; ++y) {
		uint8_t* pixel = PixelAddress(destination, (uint32_t)clipped.left,
			(uint32_t)y);
		for (int64_t x = clipped.left; x < clipped.right; ++x) {
			pixel[0] = 255 - pixel[0];
			pixel[1] = 255 - pixel[1];
			pixel[2] = 255 - pixel[2];
			pixel += 4;
		}
	}
	return RenderStatus::Ok;
}


RenderStatus
CopyRect(Surface& destination, int64_t destinationX, int64_t destinationY,
	const Surface& source, Rect sourceRect)
{
	RenderStatus status = ValidateSurface(destination);
	if (status != RenderStatus::Ok)
		return status;
	status = ValidateSurface(source);
	if (status != RenderStatus::Ok)
		return status;
	if (destination.format != source.format)
		return RenderStatus::UnsupportedFormat;

	ClippedRect sourceClip;
	ClippedRect destinationClip;
	if (!ClipCopy(destination, destinationX, destinationY, source,
			sourceRect, &sourceClip, &destinationClip)) {
		return RenderStatus::Ok;
	}

	const size_t rowBytes = (size_t)(sourceClip.right - sourceClip.left) * 4;
	const int64_t height = sourceClip.bottom - sourceClip.top;
	const bool sameSurface = destination.bits == source.bits;
	const bool reverseRows = sameSurface
		&& destinationClip.top > sourceClip.top
		&& destinationClip.top < sourceClip.bottom;

	for (int64_t row = 0; row < height; ++row) {
		const int64_t index = reverseRows ? height - row - 1 : row;
		uint8_t* sourceRow = PixelAddress(source,
			(uint32_t)sourceClip.left, (uint32_t)(sourceClip.top + index));
		uint8_t* destinationRow = PixelAddress(destination,
			(uint32_t)destinationClip.left,
			(uint32_t)(destinationClip.top + index));
		memmove(destinationRow, sourceRow, rowBytes);
	}
	return RenderStatus::Ok;
}


RenderStatus
BlendRect(Surface& destination, int64_t destinationX, int64_t destinationY,
	const Surface& source, Rect sourceRect, uint8_t globalAlpha)
{
	RenderStatus status = ValidateSurface(destination);
	if (status != RenderStatus::Ok)
		return status;
	status = ValidateSurface(source);
	if (status != RenderStatus::Ok)
		return status;
	if (globalAlpha == 0)
		return RenderStatus::Ok;

	ClippedRect sourceClip;
	ClippedRect destinationClip;
	if (!ClipCopy(destination, destinationX, destinationY, source,
			sourceRect, &sourceClip, &destinationClip)) {
		return RenderStatus::Ok;
	}

	const int64_t width = sourceClip.right - sourceClip.left;
	const int64_t height = sourceClip.bottom - sourceClip.top;
	if (destination.bits == source.bits
		&& (destinationClip.left != sourceClip.left
			|| destinationClip.top != sourceClip.top
			|| destinationClip.right != sourceClip.right
			|| destinationClip.bottom != sourceClip.bottom)) {
		// In-place compositing with shifted overlapping rectangles would
		// overwrite source pixels before they are consumed. Callers can use
		// a temporary surface when they need that operation.
		return RenderStatus::InvalidArgument;
	}
	for (int64_t y = 0; y < height; ++y) {
		for (int64_t x = 0; x < width; ++x) {
			const uint8_t* src = PixelAddress(source,
				(uint32_t)(sourceClip.left + x),
				(uint32_t)(sourceClip.top + y));
			uint8_t* dst = PixelAddress(destination,
				(uint32_t)(destinationClip.left + x),
				(uint32_t)(destinationClip.top + y));

			uint8_t sr, sg, sb, sa;
			uint8_t dr, dg, db, da;
			ReadPixel(src, source.format, sr, sg, sb, sa);
			ReadPixel(dst, destination.format, dr, dg, db, da);

			const uint32_t sourceAlpha = Divide255((uint32_t)sa
				* globalAlpha);
			const uint32_t inverseAlpha = 255 - sourceAlpha;
			const uint32_t outputAlpha = sourceAlpha
				+ Divide255((uint32_t)da * inverseAlpha);

			uint8_t outR = 0, outG = 0, outB = 0;
			if (outputAlpha != 0) {
				const uint32_t premulR = (uint32_t)sr * sourceAlpha
					+ Divide255((uint32_t)dr * da * inverseAlpha);
				const uint32_t premulG = (uint32_t)sg * sourceAlpha
					+ Divide255((uint32_t)dg * da * inverseAlpha);
				const uint32_t premulB = (uint32_t)sb * sourceAlpha
					+ Divide255((uint32_t)db * da * inverseAlpha);
				outR = (uint8_t)((premulR + outputAlpha / 2)
					/ outputAlpha);
				outG = (uint8_t)((premulG + outputAlpha / 2)
					/ outputAlpha);
				outB = (uint8_t)((premulB + outputAlpha / 2)
					/ outputAlpha);
			}
			WritePixel(dst, destination.format, outR, outG, outB,
				(uint8_t)outputAlpha);
		}
	}
	return RenderStatus::Ok;
}


RenderStatus
TransparentCopyRect(Surface& destination, int64_t destinationX,
	int64_t destinationY, const Surface& source, Rect sourceRect,
	Color transparentColor)
{
	RenderStatus status = ValidateSurface(destination);
	if (status != RenderStatus::Ok)
		return status;
	status = ValidateSurface(source);
	if (status != RenderStatus::Ok)
		return status;
	if (destination.format != source.format)
		return RenderStatus::UnsupportedFormat;

	ClippedRect sourceClip;
	ClippedRect destinationClip;
	if (!ClipCopy(destination, destinationX, destinationY, source,
			sourceRect, &sourceClip, &destinationClip)) {
		return RenderStatus::Ok;
	}

	const int64_t width = sourceClip.right - sourceClip.left;
	const int64_t height = sourceClip.bottom - sourceClip.top;
	const bool sameSurface = destination.bits == source.bits;
	const bool reverseRows = sameSurface
		&& destinationClip.top > sourceClip.top
		&& destinationClip.top < sourceClip.bottom;
	const bool reverseColumns = sameSurface
		&& destinationClip.left > sourceClip.left
		&& destinationClip.left < sourceClip.right;

	for (int64_t row = 0; row < height; ++row) {
		const int64_t y = reverseRows ? height - row - 1 : row;
		for (int64_t column = 0; column < width; ++column) {
			const int64_t x = reverseColumns
				? width - column - 1 : column;
			const uint8_t* src = PixelAddress(source,
				(uint32_t)(sourceClip.left + x),
				(uint32_t)(sourceClip.top + y));
			uint8_t* dst = PixelAddress(destination,
				(uint32_t)(destinationClip.left + x),
				(uint32_t)(destinationClip.top + y));

			uint8_t red, green, blue, alpha;
			ReadPixel(src, source.format, red, green, blue, alpha);
			const bool transparent = red == transparentColor.red
				&& green == transparentColor.green
				&& blue == transparentColor.blue
				&& (source.format == PixelFormat::BGRA8888Opaque
					|| alpha == transparentColor.alpha);
			if (!transparent) {
				WritePixel(dst, destination.format, red, green, blue,
					alpha);
			}
		}
	}
	return RenderStatus::Ok;
}



} // namespace amdgpu_rdna4
