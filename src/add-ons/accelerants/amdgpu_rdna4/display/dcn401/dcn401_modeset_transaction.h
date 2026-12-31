/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Transactional single-pipeline DCN401 modeset coordinator.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DCN401_MODESET_TRANSACTION_H
#define HAIKU_AMDGPU_RDNA4_DCN401_MODESET_TRANSACTION_H

#include <stdint.h>

namespace amdgpu_rdna4 {

enum class Dcn401ModesetStage : uint8_t {
	None,
	Validate,
	AcquireClocks,
	ProgramPipe,
	ConfigureLink,
	EnableStream,
	Complete
};

enum class Dcn401ModesetStatus : uint8_t {
	Ok,
	InvalidArgument,
	ValidationFailed,
	ClockAcquireFailed,
	PipeProgramFailed,
	LinkConfigureFailed,
	StreamEnableFailed,
	RollbackFailed
};

struct Dcn401ModesetResult {
	Dcn401ModesetStatus status;
	Dcn401ModesetStage failedStage;
	uint8_t rollbackFailureMask;
	bool committed;

	Dcn401ModesetResult()
		:
		status(Dcn401ModesetStatus::InvalidArgument),
		failedStage(Dcn401ModesetStage::None),
		rollbackFailureMask(0),
		committed(false)
	{
	}
};

class Dcn401ModesetOps {
public:
	virtual ~Dcn401ModesetOps() {}

	// ValidateMode must be side-effect free. The remaining forward methods
	// may partially change hardware even when they return false; their
	// matching rollback method is therefore called after every attempt.
	virtual bool ValidateMode() = 0;
	virtual bool AcquireClocks() = 0;
	virtual bool ProgramPipe() = 0;
	virtual bool ConfigureLink() = 0;
	virtual bool EnableStream() = 0;

	// Rollback methods must be safe when their forward operation only partly
	// completed. They are called in strict reverse order.
	virtual bool DisableStream() = 0;
	virtual bool ResetLink() = 0;
	virtual bool RestorePipe() = 0;
	virtual bool ReleaseClocks() = 0;
};

Dcn401ModesetResult ExecuteDcn401Modeset(Dcn401ModesetOps* ops);

} // namespace amdgpu_rdna4

#endif
