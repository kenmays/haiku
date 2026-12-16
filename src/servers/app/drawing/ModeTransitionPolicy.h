/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef APP_SERVER_MODE_TRANSITION_POLICY_H
#define APP_SERVER_MODE_TRANSITION_POLICY_H


#include <SupportDefs.h>


namespace ModeTransitionPolicy {

inline bool
IsUsableAfterFailure(bool hadPreviousMode, bool previousModeRestored)
{
	return hadPreviousMode && previousModeRestored;
}


inline bool
ShouldUseBackBuffer(bool modeValid, bool backBufferAvailable)
{
	return !modeValid || backBufferAvailable;
}


inline bool
CanExposeBackBuffer(bool modeValid, bool backBufferAvailable)
{
	return modeValid && backBufferAvailable;
}


inline bool
IsBackBufferCompatible(bool backBufferAvailable, int32 backBufferWidth,
	int32 backBufferHeight, int32 modeWidth, int32 modeHeight)
{
	return backBufferAvailable && backBufferWidth == modeWidth
		&& backBufferHeight == modeHeight;
}


inline bool
CalculateMinimumBytesPerRow(uint32 width, uint32 pixelChunk,
	uint32 pixelsPerChunk, uint32 rowAlignment,
	uint32& minimumBytesPerRow)
{
	if (width == 0 || pixelChunk == 0 || pixelsPerChunk == 0
		|| rowAlignment == 0) {
		return false;
	}

	uint32 chunks = width / pixelsPerChunk;
	if (width % pixelsPerChunk != 0)
		chunks++;

	if (chunks > (uint32)-1 / pixelChunk)
		return false;

	uint32 rowBytes = chunks * pixelChunk;
	uint32 remainder = rowBytes % rowAlignment;
	if (remainder != 0) {
		uint32 padding = rowAlignment - remainder;
		if (rowBytes > (uint32)-1 - padding)
			return false;
		rowBytes += padding;
	}

	minimumBytesPerRow = rowBytes;
	return true;
}


inline bool
IsFrameBufferConfigUsable(bool hasFrameBuffer, uint32 bytesPerRow,
	uint32 minimumBytesPerRow)
{
	return hasFrameBuffer && minimumBytesPerRow != 0
		&& bytesPerRow >= minimumBytesPerRow;
}

} // namespace ModeTransitionPolicy


#endif // APP_SERVER_MODE_TRANSITION_POLICY_H
