#include "accelerant_2d.h"

namespace amdgpu_rdna4 {

Color
UnpackHaikuAccelerantColor(uint32_t color)
{
	return {
		(uint8_t)((color >> 16) & 0xff),
		(uint8_t)((color >> 8) & 0xff),
		(uint8_t)(color & 0xff),
		(uint8_t)((color >> 24) & 0xff)
	};
}


RenderStatus
FillRectangleList(Surface& surface, uint32_t color,
	const Rdna4FillRectParams* rectangles, uint32_t count)
{
	if (count != 0 && rectangles == nullptr)
		return RenderStatus::InvalidArgument;
	const Color unpacked = UnpackHaikuAccelerantColor(color);
	for (uint32_t i = 0; i < count; ++i) {
		const Rdna4FillRectParams& rect = rectangles[i];
		if (rect.right < rect.left || rect.bottom < rect.top)
			return RenderStatus::InvalidArgument;
		RenderStatus status = FillRect(surface, {
			rect.left, rect.top, (int64_t)rect.right + 1,
			(int64_t)rect.bottom + 1
		}, unpacked);
		if (status != RenderStatus::Ok)
			return status;
	}
	return RenderStatus::Ok;
}


RenderStatus
InvertRectangleList(Surface& surface,
	const Rdna4FillRectParams* rectangles, uint32_t count)
{
	if (count != 0 && rectangles == nullptr)
		return RenderStatus::InvalidArgument;
	for (uint32_t i = 0; i < count; ++i) {
		const Rdna4FillRectParams& rect = rectangles[i];
		if (rect.right < rect.left || rect.bottom < rect.top)
			return RenderStatus::InvalidArgument;
		RenderStatus status = InvertRect(surface, {
			rect.left, rect.top, (int64_t)rect.right + 1,
			(int64_t)rect.bottom + 1
		});
		if (status != RenderStatus::Ok)
			return status;
	}
	return RenderStatus::Ok;
}


RenderStatus
ScreenToScreenBlitList(Surface& surface,
	const Rdna4BlitParams* blits, uint32_t count)
{
	if (count != 0 && blits == nullptr)
		return RenderStatus::InvalidArgument;
	for (uint32_t i = 0; i < count; ++i) {
		const Rdna4BlitParams& blit = blits[i];
		const int64_t width = (int64_t)blit.widthMinusOne + 1;
		const int64_t height = (int64_t)blit.heightMinusOne + 1;
		RenderStatus status = CopyRect(surface, blit.destLeft,
			blit.destTop, surface, {
				blit.srcLeft, blit.srcTop,
				(int64_t)blit.srcLeft + width,
				(int64_t)blit.srcTop + height
			});
		if (status != RenderStatus::Ok)
			return status;
	}
	return RenderStatus::Ok;
}



RenderStatus
TransparentBlitList(Surface& surface, uint32_t transparentColor,
	const Rdna4BlitParams* blits, uint32_t count)
{
	if (count != 0 && blits == nullptr)
		return RenderStatus::InvalidArgument;
	const Color key = UnpackHaikuAccelerantColor(transparentColor);
	for (uint32_t i = 0; i < count; ++i) {
		const Rdna4BlitParams& blit = blits[i];
		const int64_t width = (int64_t)blit.widthMinusOne + 1;
		const int64_t height = (int64_t)blit.heightMinusOne + 1;
		RenderStatus status = TransparentCopyRect(surface,
			blit.destLeft, blit.destTop, surface, {
				blit.srcLeft, blit.srcTop,
				(int64_t)blit.srcLeft + width,
				(int64_t)blit.srcTop + height
			}, key);
		if (status != RenderStatus::Ok)
			return status;
	}
	return RenderStatus::Ok;
}




RenderStatus
FillSpanList(Surface& surface, uint32_t color, const uint16_t* spans,
	uint32_t count)
{
	if ((count != 0 && spans == nullptr)
		|| count > UINT32_MAX / 3) {
		return RenderStatus::InvalidArgument;
	}
	const Color unpacked = UnpackHaikuAccelerantColor(color);
	for (uint32_t i = 0; i < count; ++i) {
		const uint16_t y = spans[i * 3];
		const uint16_t left = spans[i * 3 + 1];
		const uint16_t right = spans[i * 3 + 2];
		if (right < left)
			return RenderStatus::InvalidArgument;
		RenderStatus status = FillRect(surface, {
			left, y, (int64_t)right + 1, (int64_t)y + 1
		}, unpacked);
		if (status != RenderStatus::Ok)
			return status;
	}
	return RenderStatus::Ok;
}

} // namespace amdgpu_rdna4
