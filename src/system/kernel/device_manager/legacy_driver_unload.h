/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */
#ifndef LEGACY_DRIVER_UNLOAD_H
#define LEGACY_DRIVER_UNLOAD_H


#include <stddef.h>


/*
 * Run the optional legacy-driver unload preflight before destroying any
 * driver state or releasing the add-on image. A failed preflight leaves all
 * teardown callbacks untouched so the caller can retain the image and retry.
 */
template<typename Status, typename PrepareUnload, typename UninitDriver,
	typename UninitHardware, typename UnloadImage>
Status
UnloadLegacyDriver(Status successStatus, PrepareUnload prepareUnload,
	UninitDriver uninitDriver, UninitHardware uninitHardware,
	UnloadImage unloadImage)
{
	Status status = successStatus;
	if (prepareUnload != NULL)
		status = prepareUnload();
	if (status != successStatus)
		return status;

	if (uninitDriver != NULL)
		uninitDriver();
	if (uninitHardware != NULL)
		uninitHardware();
	unloadImage();
	return successStatus;
}


#endif // LEGACY_DRIVER_UNLOAD_H
