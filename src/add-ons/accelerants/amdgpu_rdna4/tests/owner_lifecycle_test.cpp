/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */

#include "../kernel/owner_lifecycle.h"

#include <assert.h>
#include <stdint.h>


typedef int32_t status_t;

static const status_t kOk = 0;
static const status_t kBusy = -1;
static const status_t kError = -2;


struct FakeOwner {
	status_t shutdownStatus;
	bool pendingCleanup;
	int shutdownCalls;

	status_t Shutdown()
	{
		shutdownCalls++;
		return shutdownStatus;
	}

	bool HasPendingCleanup() const
	{
		return pendingCleanup;
	}
};


int
main()
{
	FakeOwner first = {kOk, false, 0};
	FakeOwner second = {kBusy, true, 0};
	FakeOwner* owners[] = {&first, &second};

	auto ownerAt = [&owners](size_t index) { return owners[index]; };
	status_t status = ShutdownLegacyDriverOwners(kOk, kBusy, 2, ownerAt);
	assert(status == kBusy);
	assert(first.shutdownCalls == 1);
	assert(second.shutdownCalls == 1);

	// A retry must revisit both stable owners; the first remains allocated
	// even though its own shutdown completed on the earlier attempt.
	second.shutdownStatus = kOk;
	second.pendingCleanup = false;
	status = ShutdownLegacyDriverOwners(kOk, kBusy, 2, ownerAt);
	assert(status == kOk);
	assert(first.shutdownCalls == 2);
	assert(second.shutdownCalls == 2);

	// A nominally successful Shutdown is not enough if ownership remains.
	second.pendingCleanup = true;
	status = ShutdownLegacyDriverOwners(kOk, kBusy, 2, ownerAt);
	assert(status == kBusy);
	assert(first.shutdownCalls == 3);
	assert(second.shutdownCalls == 3);

	// A failing owner status propagates without being mistaken for clean.
	second.shutdownStatus = kError;
	second.pendingCleanup = false;
	status = ShutdownLegacyDriverOwners(kOk, kBusy, 2, ownerAt);
	assert(status == kError);

	return 0;
}
