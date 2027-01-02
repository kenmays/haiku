#include <assert.h>
#include <stdint.h>
#include <stddef.h>

typedef int32_t status_t;
static const status_t B_OK = 0;
static const status_t B_ERROR = -1;
static const status_t B_ENTRY_NOT_FOUND = -2;
static const status_t B_BUSY = -3;

#include "../pci_unreserve_nodes.h"

struct FakeNode {
	bool exists;
	int references;
};

struct FakeDeviceManager {
	FakeNode driver;
	FakeNode legacy;
	status_t childLookupStatus;
	status_t driverUnregisterStatus;
	status_t legacyUnregisterStatus;
	int driverUnregisterCalls;
	int legacyUnregisterCalls;

	status_t get_next_child_node(FakeNode*, const void*, FakeNode** child)
	{
		if (childLookupStatus != B_OK) {
			*child = NULL;
			return childLookupStatus;
		}
		if (!driver.exists) {
			*child = NULL;
			return B_ENTRY_NOT_FOUND;
		}
		++driver.references;
		*child = &driver;
		return B_OK;
	}

	status_t unregister_node(FakeNode* node)
	{
		if (node == &driver) {
			++driverUnregisterCalls;
			if (driverUnregisterStatus == B_OK) {
				driver.exists = false;
				--driver.references; // remove tree ownership
			}
			return driverUnregisterStatus;
		}
		assert(node == &legacy);
		++legacyUnregisterCalls;
		if (legacyUnregisterStatus == B_OK) {
			legacy.exists = false;
			--legacy.references; // remove tree ownership
		}
		return legacyUnregisterStatus;
	}

	void put_node(FakeNode* node)
	{
		assert(node->references > 0);
		--node->references;
	}
};

static FakeDeviceManager
MakeManager()
{
	FakeDeviceManager manager = {};
	manager.driver.exists = true;
	manager.driver.references = 1; // manager-owned baseline
	manager.legacy.exists = true;
	manager.legacy.references = 2; // manager + caller reference
	manager.childLookupStatus = B_OK;
	manager.driverUnregisterStatus = B_OK;
	manager.legacyUnregisterStatus = B_OK;
	return manager;
}

int
main()
{
	const int attributes = 0;

	// Child removal succeeds; parent removal fails. Retry must tolerate the
	// now-missing child and still unregister the legacy parent.
	{
		FakeDeviceManager manager = MakeManager();
		manager.legacyUnregisterStatus = B_BUSY;
		assert(UnregisterPciLegacyReservationNodes(&manager,
			&manager.legacy, &attributes) == B_BUSY);
		assert(!manager.driver.exists && manager.legacy.exists);
		assert(manager.driver.references == 0);
		assert(manager.legacy.references == 1);
		manager.legacyUnregisterStatus = B_OK;
		++manager.legacy.references; // fresh lookup reference for retry
		assert(UnregisterPciLegacyReservationNodes(&manager,
			&manager.legacy, &attributes) == B_OK);
		assert(!manager.legacy.exists);
		assert(manager.driverUnregisterCalls == 1);
		assert(manager.legacyUnregisterCalls == 2);
		assert(manager.legacy.references == 0);
	}

	// Driver-child unregister failure must not remove the parent and must
	// release both temporary references correctly.
	{
		FakeDeviceManager manager = MakeManager();
		manager.driverUnregisterStatus = B_ERROR;
		assert(UnregisterPciLegacyReservationNodes(&manager,
			&manager.legacy, &attributes) == B_ERROR);
		assert(manager.driver.exists && manager.legacy.exists);
		assert(manager.legacyUnregisterCalls == 0);
		assert(manager.driver.references == 1);
		assert(manager.legacy.references == 1);
	}

	// A missing child is a valid partial-cleanup state.
	{
		FakeDeviceManager manager = MakeManager();
		manager.driver.exists = false;
		assert(UnregisterPciLegacyReservationNodes(&manager,
			&manager.legacy, &attributes) == B_OK);
		assert(manager.legacyUnregisterCalls == 1);
		assert(!manager.legacy.exists);
		assert(manager.legacy.references == 0);
	}

	// An unexpected child lookup error propagates without unregistering the
	// parent, preserving ownership for another retry.
	{
		FakeDeviceManager manager = MakeManager();
		manager.childLookupStatus = B_BUSY;
		assert(UnregisterPciLegacyReservationNodes(&manager,
			&manager.legacy, &attributes) == B_BUSY);
		assert(manager.legacy.exists);
		assert(manager.legacyUnregisterCalls == 0);
		assert(manager.legacy.references == 1);
	}

	return 0;
}
