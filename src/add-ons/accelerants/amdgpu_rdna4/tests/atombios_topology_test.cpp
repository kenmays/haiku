#include "../kernel/atombios_topology.h"

#include <assert.h>
#include <stdint.h>

using namespace amdgpu_rdna4;

int
main()
{
	const AtomDisplayPath paths[] = {
		// Deliberately shuffled: resolution must use object IDs, not index.
		{0x200, 0x31, 0, 1, 0, 2, 0, 0, 0},
		{0x100, 0x20, 0x21, 2, 1, 2, 0, 0, 0}
	};
	const AtomInternalEncoderRoute routes[] = {
		{0x31, 3, 4, 2},
		{0x21, 1, 2, 0}
	};
	const Dcn401RoutingLimits limits = {4, 4, 4};
	Dcn401ConnectorRoute result = {};

	// First encoder is external; the second is the internal DCN link encoder.
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2, routes, 2,
		limits, &result) == AtomTopologyStatus::Ok);
	assert(result.connectorObjectId == 0x100);
	assert(result.encoderObjectId == 0x21);
	assert(result.transmitterIndex == 1);
	assert(result.auxChannel == 2);
	assert(result.hpdSource == 0);

	// Another connector resolves independently, including max valid indices.
	assert(ResolveDcn401ConnectorRoute(0x200, paths, 2, routes, 2,
		limits, &result) == AtomTopologyStatus::Ok);
	assert(result.encoderObjectId == 0x31);
	assert(result.transmitterIndex == 3);
	assert(result.auxChannel == 4);
	assert(result.hpdSource == 2);

	assert(ResolveDcn401ConnectorRoute(0x999, paths, 2, routes, 2,
		limits, &result) == AtomTopologyStatus::ConnectorNotFound);

	const AtomDisplayPath duplicatePaths[] = {
		{0x100, 0x20, 0, 0, 0, 2, 0, 0, 0},
		{0x100, 0x21, 0, 0, 0, 2, 0, 0, 0}
	};
	assert(ResolveDcn401ConnectorRoute(0x100, duplicatePaths, 2,
		routes, 2, limits, &result) == AtomTopologyStatus::DuplicateConnectorPath);

	const AtomInternalEncoderRoute duplicateRoutes[] = {
		{0x21, 1, 2, 0}, {0x21, 2, 3, 1}
	};
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2,
		duplicateRoutes, 2, limits, &result)
		== AtomTopologyStatus::DuplicateEncoderRoute);

	const AtomInternalEncoderRoute ambiguousRoutes[] = {
		{0x20, 0, 1, 0}, {0x21, 1, 2, 1}
	};
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2,
		ambiguousRoutes, 2, limits, &result)
		== AtomTopologyStatus::AmbiguousInternalEncoderRoute);

	// Path layout v3 has no second-encoder object or record offset.
	const AtomDisplayPath pathV3[] = {
		{0x300, 0x31, 0, 3, 0, 3, 0x20, 0x30, 0}
	};
	assert(ResolveDcn401ConnectorRoute(0x300, pathV3, 1, routes, 2,
		limits, &result) == AtomTopologyStatus::Ok);

	const AtomDisplayPath malformedV3[] = {
		{0x300, 0x31, 0x21, 3, 0, 3, 0x20, 0x30, 0x40}
	};
	assert(ResolveDcn401ConnectorRoute(0x300, malformedV3, 1, routes, 2,
		limits, &result) == AtomTopologyStatus::InvalidPathRecord);

	const AtomDisplayPath genericPath[] = {
		{0x300, 0, 0, 3, 0, 2, 0x20, 0, 0}
	};
	assert(ResolveDcn401ConnectorRoute(0x300, genericPath, 1, routes, 2,
		limits, &result) == AtomTopologyStatus::InvalidPathRecord);

	const AtomDisplayPath unknownVersion[] = {
		{0x300, 0x31, 0, 3, 0, 4, 0x20, 0x30, 0}
	};
	assert(ResolveDcn401ConnectorRoute(0x300, unknownVersion, 1, routes, 2,
		limits, &result) == AtomTopologyStatus::InvalidPathRecord);

	const AtomInternalEncoderRoute invalidAux[] = {{0x21, 1, 0, 0}};
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2, invalidAux, 1,
		limits, &result) == AtomTopologyStatus::InvalidHardwareIndex);

	const Dcn401RoutingLimits fewerAux = {4, 3, 4};
	assert(ResolveDcn401ConnectorRoute(0x200, paths, 2, routes, 2,
		fewerAux, &result) == AtomTopologyStatus::InvalidHardwareIndex);
	const Dcn401RoutingLimits invalidLimits = {4, 0, 4};
	assert(ResolveDcn401ConnectorRoute(0x200, paths, 2, routes, 2,
		invalidLimits, &result) == AtomTopologyStatus::InvalidResourceLimits);


	const AtomInternalEncoderRoute invalidTransmitter[] = {
		{0x21, kDcn401LinkEncoderCount, 2, 0}
	};
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2,
		invalidTransmitter, 1, limits, &result)
		== AtomTopologyStatus::InvalidHardwareIndex);

	assert(ResolveDcn401ConnectorRoute(0, paths, 2, routes, 2,
		limits, &result) == AtomTopologyStatus::InvalidArgument);
	assert(ResolveDcn401ConnectorRoute(0x100, nullptr, 2, routes, 2,
		limits, &result) == AtomTopologyStatus::InvalidArgument);
	assert(ResolveDcn401ConnectorRoute(0x100, paths, 2, routes, 2,
		limits, nullptr) == AtomTopologyStatus::InvalidArgument);

	return 0;
}
