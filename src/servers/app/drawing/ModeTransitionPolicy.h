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
CalculateMinimumBytesPerRow(uint32 width, uint32 bytesPerPixel,
	uint32& minimumBytesPerRow)
{
	if (width == 0 || bytesPerPixel == 0
		|| width > (uint32)-1 / bytesPerPixel) {
		return false;
	}

	minimumBytesPerRow = width * bytesPerPixel;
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
