/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_AMDGPU_RDNA4_OWNER_LIFECYCLE_H
#define HAIKU_AMDGPU_RDNA4_OWNER_LIFECYCLE_H


#include <stddef.h>


/*
 * Retry shutdown for every persistent per-function owner. Do not permit
 * driver unload while any owner reports an error or retains cleanup state.
 */
template<typename Status, typename OwnerAt>
Status
ShutdownLegacyDriverOwners(Status successStatus, Status busyStatus,
	size_t ownerCount, OwnerAt ownerAt)
{
	for (size_t i = 0; i < ownerCount; ++i) {
		auto* owner = ownerAt(i);
		if (owner == NULL)
			continue;

		Status status = owner->Shutdown();
		if (status != successStatus)
			return status;
		if (owner->HasPendingCleanup())
			return busyStatus;
	}

	return successStatus;
}


#endif // HAIKU_AMDGPU_RDNA4_OWNER_LIFECYCLE_H
