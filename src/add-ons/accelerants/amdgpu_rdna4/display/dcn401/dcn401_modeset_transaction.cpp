#include "dcn401_modeset_transaction.h"

namespace amdgpu_rdna4 {

namespace {

static const uint8_t kRollbackStream = 1 << 0;
static const uint8_t kRollbackLink = 1 << 1;
static const uint8_t kRollbackPipe = 1 << 2;
static const uint8_t kRollbackClocks = 1 << 3;

static void
Rollback(Dcn401ModesetOps& ops, uint8_t attempted,
	uint8_t* failureMask)
{
	*failureMask = 0;
	if ((attempted & kRollbackStream) != 0 && !ops.DisableStream())
		*failureMask |= kRollbackStream;
	if ((attempted & kRollbackLink) != 0 && !ops.ResetLink())
		*failureMask |= kRollbackLink;
	if ((attempted & kRollbackPipe) != 0 && !ops.RestorePipe())
		*failureMask |= kRollbackPipe;
	if ((attempted & kRollbackClocks) != 0 && !ops.ReleaseClocks())
		*failureMask |= kRollbackClocks;
}

} // anonymous namespace


Dcn401ModesetResult
ExecuteDcn401Modeset(Dcn401ModesetOps* ops)
{
	Dcn401ModesetResult result;
	if (ops == nullptr)
		return result;

	if (!ops->ValidateMode()) {
		result.status = Dcn401ModesetStatus::ValidationFailed;
		result.failedStage = Dcn401ModesetStage::Validate;
		return result;
	}

	uint8_t attempted = 0;
	if (!(attempted & kRollbackClocks)) {
		attempted |= kRollbackClocks;
		if (!ops->AcquireClocks()) {
			result.status = Dcn401ModesetStatus::ClockAcquireFailed;
			result.failedStage = Dcn401ModesetStage::AcquireClocks;
			goto rollback;
		}
	}

	attempted |= kRollbackPipe;
	if (!ops->ProgramPipe()) {
		result.status = Dcn401ModesetStatus::PipeProgramFailed;
		result.failedStage = Dcn401ModesetStage::ProgramPipe;
		goto rollback;
	}

	attempted |= kRollbackLink;
	if (!ops->ConfigureLink()) {
		result.status = Dcn401ModesetStatus::LinkConfigureFailed;
		result.failedStage = Dcn401ModesetStage::ConfigureLink;
		goto rollback;
	}

	attempted |= kRollbackStream;
	if (!ops->EnableStream()) {
		result.status = Dcn401ModesetStatus::StreamEnableFailed;
		result.failedStage = Dcn401ModesetStage::EnableStream;
		goto rollback;
	}

	result.status = Dcn401ModesetStatus::Ok;
	result.failedStage = Dcn401ModesetStage::Complete;
	result.committed = true;
	return result;

rollback:
	Rollback(*ops, attempted, &result.rollbackFailureMask);
	if (result.rollbackFailureMask != 0)
		result.status = Dcn401ModesetStatus::RollbackFailed;
	return result;
}

} // namespace amdgpu_rdna4
