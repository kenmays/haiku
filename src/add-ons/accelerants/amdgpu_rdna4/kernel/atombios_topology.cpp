#include "atombios_topology.h"

namespace amdgpu_rdna4 {

namespace {

static const AtomInternalEncoderRoute*
FindRoute(uint16_t objectId, const AtomInternalEncoderRoute* routes,
	size_t routeCount, bool* duplicate)
{
	const AtomInternalEncoderRoute* match = nullptr;
	*duplicate = false;
	for (size_t i = 0; i < routeCount; ++i) {
		if (routes[i].encoderObjectId != objectId)
			continue;
		if (match != nullptr) {
			*duplicate = true;
			return nullptr;
		}
		match = &routes[i];
	}
	return match;
}

static bool
IsValidRoute(const AtomInternalEncoderRoute& route,
	const Dcn401RoutingLimits& limits)
{
	return route.encoderObjectId != 0
		&& route.transmitterIndex < limits.transmitterCount
		&& route.auxChannel >= 1
		&& route.auxChannel <= limits.auxChannelCount
		&& route.hpdSource < limits.hpdSourceCount;
}

} // anonymous namespace


AtomTopologyStatus
ResolveDcn401ConnectorRoute(uint16_t connectorObjectId,
	const AtomDisplayPath* paths, size_t pathCount,
	const AtomInternalEncoderRoute* routes, size_t routeCount,
	const Dcn401RoutingLimits& limits, Dcn401ConnectorRoute* result)
{
	if (connectorObjectId == 0 || paths == nullptr || pathCount == 0
		|| (routeCount != 0 && routes == nullptr) || result == nullptr) {
		return AtomTopologyStatus::InvalidArgument;
	}
	if (limits.transmitterCount == 0
		|| limits.transmitterCount > kDcn401LinkEncoderCount
		|| limits.auxChannelCount == 0
		|| limits.auxChannelCount > kDcn401AuxChannelCount
		|| limits.hpdSourceCount == 0
		|| limits.hpdSourceCount > kDcn401HpdSourceCount) {
		return AtomTopologyStatus::InvalidResourceLimits;
	}

	const AtomDisplayPath* path = nullptr;
	for (size_t i = 0; i < pathCount; ++i) {
		if (paths[i].displayObjectId != connectorObjectId)
			continue;
		if (path != nullptr)
			return AtomTopologyStatus::DuplicateConnectorPath;
		path = &paths[i];
	}
	if (path == nullptr)
		return AtomTopologyStatus::ConnectorNotFound;
	if (path->pathLayoutVersion != 2 && path->pathLayoutVersion != 3)
		return AtomTopologyStatus::InvalidPathRecord;
	// Linux enumerates connector paths only when encoderobjid is nonzero;
	// zero identifies an auxiliary/generic display path, not a connector.
	if (path->encoderObjectId == 0)
		return AtomTopologyStatus::InvalidPathRecord;
	if (path->pathLayoutVersion == 3
		&& (path->externalEncoderObjectId != 0
			|| path->encoderRecordOffset != 0
			|| path->externalEncoderRecordOffset != 0)) {
		return AtomTopologyStatus::InvalidPathRecord;
	}

	bool firstDuplicate = false;
	bool secondDuplicate = false;
	const AtomInternalEncoderRoute* first = path->encoderObjectId != 0
		? FindRoute(path->encoderObjectId, routes, routeCount,
			&firstDuplicate) : nullptr;
	const AtomInternalEncoderRoute* second =
		path->externalEncoderObjectId != 0
		? FindRoute(path->externalEncoderObjectId, routes, routeCount,
			&secondDuplicate) : nullptr;

	if (firstDuplicate || secondDuplicate)
		return AtomTopologyStatus::DuplicateEncoderRoute;
	if (first != nullptr && second != nullptr)
		return AtomTopologyStatus::AmbiguousInternalEncoderRoute;

	const AtomInternalEncoderRoute* selected = first != nullptr
		? first : second;
	if (selected == nullptr)
		return AtomTopologyStatus::NoInternalEncoderRoute;
	if (!IsValidRoute(*selected, limits))
		return AtomTopologyStatus::InvalidHardwareIndex;

	Dcn401ConnectorRoute resolved = {};
	resolved.connectorObjectId = connectorObjectId;
	resolved.encoderObjectId = selected->encoderObjectId;
	resolved.transmitterIndex = selected->transmitterIndex;
	resolved.auxChannel = selected->auxChannel;
	resolved.hpdSource = selected->hpdSource;
	*result = resolved;
	return AtomTopologyStatus::Ok;
}

} // namespace amdgpu_rdna4
