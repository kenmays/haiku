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
IsFrameBufferConfigUsable(bool hasFrameBuffer, uint32 bytesPerRow)
{
	return hasFrameBuffer && bytesPerRow != 0;
}

} // namespace ModeTransitionPolicy


#endif // APP_SERVER_MODE_TRANSITION_POLICY_H
