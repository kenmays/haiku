#include "../display/dcn401/dcn401_modeset_transaction.h"

#include <assert.h>
#include <stdint.h>
#include <vector>

using namespace amdgpu_rdna4;

class FakeModesetOps : public Dcn401ModesetOps {
public:
	enum Failure {
		kNoFailure,
		kValidate,
		kClocks,
		kPipe,
		kLink,
		kStream
	};

	explicit FakeModesetOps(Failure failure = kNoFailure)
		:
		failure(failure),
		failRollbackMask(0),
		events()
	{
	}

	bool ValidateMode() { events.push_back(1); return failure != kValidate; }
	bool AcquireClocks() { events.push_back(2); return failure != kClocks; }
	bool ProgramPipe() { events.push_back(3); return failure != kPipe; }
	bool ConfigureLink() { events.push_back(4); return failure != kLink; }
	bool EnableStream() { events.push_back(5); return failure != kStream; }
	bool DisableStream() { events.push_back(6); return (failRollbackMask & 1) == 0; }
	bool ResetLink() { events.push_back(7); return (failRollbackMask & 2) == 0; }
	bool RestorePipe() { events.push_back(8); return (failRollbackMask & 4) == 0; }
	bool ReleaseClocks() { events.push_back(9); return (failRollbackMask & 8) == 0; }

	Failure failure;
	uint8_t failRollbackMask;
	std::vector<int> events;
};

int
main()
{
	assert(ExecuteDcn401Modeset(nullptr).status
		== Dcn401ModesetStatus::InvalidArgument);

	FakeModesetOps success;
	Dcn401ModesetResult result = ExecuteDcn401Modeset(&success);
	assert(result.status == Dcn401ModesetStatus::Ok && result.committed);
	assert(success.events == std::vector<int>({1, 2, 3, 4, 5}));

	FakeModesetOps validation(FakeModesetOps::kValidate);
	result = ExecuteDcn401Modeset(&validation);
	assert(result.status == Dcn401ModesetStatus::ValidationFailed);
	assert(validation.events == std::vector<int>({1}));

	FakeModesetOps clocks(FakeModesetOps::kClocks);
	result = ExecuteDcn401Modeset(&clocks);
	assert(result.status == Dcn401ModesetStatus::ClockAcquireFailed);
	assert(clocks.events == std::vector<int>({1, 2, 9}));

	FakeModesetOps pipe(FakeModesetOps::kPipe);
	result = ExecuteDcn401Modeset(&pipe);
	assert(result.status == Dcn401ModesetStatus::PipeProgramFailed);
	assert(pipe.events == std::vector<int>({1, 2, 3, 8, 9}));

	FakeModesetOps link(FakeModesetOps::kLink);
	result = ExecuteDcn401Modeset(&link);
	assert(result.status == Dcn401ModesetStatus::LinkConfigureFailed);
	assert(link.events == std::vector<int>({1, 2, 3, 4, 7, 8, 9}));

	FakeModesetOps stream(FakeModesetOps::kStream);
	result = ExecuteDcn401Modeset(&stream);
	assert(result.status == Dcn401ModesetStatus::StreamEnableFailed);
	assert(stream.events == std::vector<int>({1, 2, 3, 4, 5, 6, 7, 8, 9}));

	FakeModesetOps rollbackFailure(FakeModesetOps::kLink);
	rollbackFailure.failRollbackMask = 4 | 8;
	result = ExecuteDcn401Modeset(&rollbackFailure);
	assert(result.status == Dcn401ModesetStatus::RollbackFailed);
	assert(result.rollbackFailureMask == (4 | 8));
	assert(!result.committed);

	return 0;
}
