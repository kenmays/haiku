/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef APP_SERVER_MODE_TRANSITION_POLICY_H
#define APP_SERVER_MODE_TRANSITION_POLICY_H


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

} // namespace ModeTransitionPolicy


#endif // APP_SERVER_MODE_TRANSITION_POLICY_H
