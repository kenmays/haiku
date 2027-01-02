#include "discovery_bootstrap.h"

namespace amdgpu_rdna4 {

DiscoveryBootstrapStatus
BuildDiscoveryTmrInputs(const DiscoveryBootstrapRegisters& registers,
	bool defaultVramSignatureValid,
	DiscoveryTmrScratchAddressSpace scratchAddressSpace, bool hasAcpiTmr,
	uint64_t acpiTmrBase, uint64_t acpiTmrSize,
	DiscoveryTmrInputs* result)
{
	if (result == nullptr)
		return DiscoveryBootstrapStatus::InvalidArgument;
	if (!registers.ifwiReady)
		return DiscoveryBootstrapStatus::IfwiNotReady;
	if (registers.rccConfigMemsizeMb == UINT32_MAX)
		return DiscoveryBootstrapStatus::InvalidVramSize;

	DiscoveryTmrInputs inputs = {};
	inputs.vramSizeBytes = (uint64_t)registers.rccConfigMemsizeMb
		* 1024 * 1024;
	inputs.defaultVramSignatureValid = defaultVramSignatureValid;
	inputs.scratchOffsetLow = registers.driverScratch0;
	inputs.scratchOffsetHigh = registers.driverScratch1;
	inputs.scratchSize = registers.driverScratch2;
	inputs.scratchAddressSpace = scratchAddressSpace;
	// The builder cannot certify firmware ownership. AcquireIpDiscovery()
	// obtains this proof from the platform reader immediately before use.
	inputs.hasAcpiTmr = hasAcpiTmr;
	inputs.acpiTmrBase = acpiTmrBase;
	inputs.acpiTmrSize = acpiTmrSize;
	*result = inputs;
	return DiscoveryBootstrapStatus::Ok;
}

} // namespace amdgpu_rdna4
