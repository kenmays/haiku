/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Small retryable legacy PCI reservation-node teardown helper. Kept as a
 * template so the exact production control flow can be exercised with a
 * fake device manager in host-side tests.
 */
#ifndef HAIKU_PCI_UNRESERVE_NODES_H
#define HAIKU_PCI_UNRESERVE_NODES_H

#include <stddef.h>

template<typename DeviceManager, typename Node, typename Attributes>
status_t
UnregisterPciLegacyReservationNodes(DeviceManager* manager, Node* legacy,
	const Attributes* driverAttributes)
{
	Node* driver = NULL;
	status_t status = manager->get_next_child_node(legacy,
		driverAttributes, &driver);
	if (status == B_OK) {
		status = manager->unregister_node(driver);
		manager->put_node(driver);
		if (status < B_OK) {
			manager->put_node(legacy);
			return status;
		}
	} else if (status != B_ENTRY_NOT_FOUND) {
		manager->put_node(legacy);
		return status;
	}

	// A previous attempt may have removed the driver child but failed to
	// remove its legacy parent. B_ENTRY_NOT_FOUND is therefore retryable.
	status = manager->unregister_node(legacy);
	manager->put_node(legacy);
	return status;
}

#endif
