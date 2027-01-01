/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * ATOMBIOS connector-to-DCN401 route input integration.
 */
#ifndef HAIKU_AMDGPU_RDNA4_ATOM_CONNECTOR_ROUTE_H
#define HAIKU_AMDGPU_RDNA4_ATOM_CONNECTOR_ROUTE_H

#include "atom_gpio_pin_lut.h"
#include "atom_object_id.h"
#include "atom_object_info.h"

namespace amdgpu_rdna4 {

// This is a validated BIOS-derived route input. HPD GPIO register data
// and the DCN HPD source selector are separate outputs; the latter follows
// AMD Display Core's explicit hpd_int_gpio_uid - 1 mapping.
struct AtomConnectorRouteInputs {
	uint16_t connectorObjectId;
	uint16_t encoderObjectId;
	uint8_t transmitterIndex;
	AtomI2cIdConfig i2cConfig;
	uint8_t auxLineMux; // Zero-based ATOMBIOS line mux / DCN AUX instance.
	uint8_t auxChannel; // One-based DCN401 link-encoder channel.
	AtomGpioPinAssignment i2cGpio;
	AtomGpioPinAssignment hpdGpio;
	uint8_t hpdPinId; // One-based AtomBIOS HPD GPIO UID.
	uint8_t hpdSource; // Zero-based DCN HPD source (UID - 1).
};

enum class AtomConnectorRouteStatus : uint8_t {
	Ok,
	InvalidArgument,
	InvalidPath,
	EncoderNotFound,
	AmbiguousEncoder,
	UnsupportedTransmitter,
	I2cRecordUnavailable,
	HpdRecordUnavailable,
	InvalidAuxChannel,
	InvalidHpdSource,
	InvalidTransmitter,
	I2cGpioNotFound,
	HpdGpioNotFound,
	AmbiguousGpioId
};

// Builds the BIOS-derived portion of a connector route. auxEngineCount must
// be the validated runtime DCN401 AUX/DDC engine count (not the static max).
// hpdSourceCount is the validated runtime DCN401 HPD source count.
AtomConnectorRouteStatus BuildAtomConnectorRouteInputs(
	const uint8_t* objectTable, size_t objectTableSize,
	const AtomDisplayObjectInfo& objectInfo, const AtomDisplayPath& path,
	const AtomGpioPinLut& gpioLut, uint8_t auxEngineCount,
	uint8_t hpdSourceCount, uint8_t transmitterCount,
	AtomConnectorRouteInputs* result);

// Resolve a complete connector route directly from a previously parsed
// display-object-info table and its connector records.
AtomTopologyStatus BuildDcn401ConnectorRouteFromAtomBios(
	uint16_t connectorObjectId, const uint8_t* objectTable,
	size_t objectTableSize, const AtomDisplayObjectInfo& objectInfo,
	const AtomGpioPinLut& gpioLut, const Dcn401RoutingLimits& limits,
	Dcn401ConnectorRoute* result);

} // namespace amdgpu_rdna4

#endif
