/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Adapter from typed HPO requests to the validated ATOMBIOS v1.7 transport.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_ATOMBIOS_V17_EXECUTOR_H
#define HAIKU_AMDGPU_RDNA4_DCN401_ATOMBIOS_V17_EXECUTOR_H

#include "atom_bios_command_table.h"
#include "dcn401_hpo_dp_backend.h"

namespace amdgpu_rdna4 {

// The transport owns the actual safe ATOM interpreter or supported firmware
// command path. This adapter supplies only a validated table view and a
// zero-initialized v1.7 payload; it never interprets ROM bytecode itself.
class Dcn401AtomBiosV17CommandTransport {
public:
	virtual ~Dcn401AtomBiosV17CommandTransport() {}
	virtual bool IsFfePresetSupported(uint8_t preset) const = 0;
	virtual bool ExecuteV17Command(
		const AtomBiosCommandTableView& table,
		const Dcn401AtomBiosTransmitterControlV17Payload& payload) = 0;
};

class Dcn401AtomBiosV17Executor
	: public Dcn401AtomBiosTransmitterControlExecutor {
public:
	Dcn401AtomBiosV17Executor(const uint8_t* bios, size_t biosSize,
		Dcn401AtomBiosV17CommandTransport& transport);

	bool IsValid() const;
	AtomBiosCommandTableStatus TableStatus() const;
	bool IsFfePresetSupported(uint8_t preset) const;
	bool Execute(const Dcn401AtomBiosTransmitterControlRequest& request);

private:
	Dcn401AtomBiosV17CommandTransport& fTransport;
	AtomBiosCommandTableStatus fTableStatus;
	AtomBiosCommandTableView fTableView;
};

} // namespace amdgpu_rdna4

#endif
