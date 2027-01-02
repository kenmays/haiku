#include "../kernel/psp_bootloader.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace amd::rdna4;

struct Fake {
	std::vector<uint32_t> commands;
	std::vector<uint32_t> addresses;
	std::vector<uint32_t> copiedSizes;
	uint32_t clearCalls = 0;
	uint32_t syncCalls = 0;
	bool clear = true;
	uint32_t aliveValue = 0;
	uint32_t readyCalls = 0;
	uint32_t delayMs = 0;
	uint32_t changedWaits = 0;
	bool ready = true;
	bool copy = true;
	bool sync = true;
	bool write = true;
	bool commandWrite = true;
	uint32_t failReadyCall = 0;
	bool aliveRead = true;
	bool changed = true;
	bool lockSucceeds = true;
	uint32_t lockCalls = 0;
	uint32_t unlockCalls = 0;
};

static bool ReadAlive(void* c, uint32_t* value)
{
	auto& f = *static_cast<Fake*>(c);
	if (!f.aliveRead) return false;
	*value = f.aliveValue;
	return true;
}
static bool WaitReady(void* c, uint32_t timeout)
{
	auto& f = *static_cast<Fake*>(c);
	assert(timeout != 0);
	++f.readyCalls;
	return f.ready && (f.failReadyCall == 0 || f.readyCalls != f.failReadyCall);
}
static bool Clear(void* c)
{
	auto& f = *static_cast<Fake*>(c);
	++f.clearCalls;
	return f.clear;
}
static bool Copy(void* c, const uint8_t*, uint32_t size)
{
	auto& f = *static_cast<Fake*>(c);
	f.copiedSizes.push_back(size);
	return f.copy;
}
static bool Sync(void* c)
{
	auto& f = *static_cast<Fake*>(c);
	++f.syncCalls;
	return f.sync;
}
static bool WriteAddress(void* c, uint32_t address)
{
	auto& f = *static_cast<Fake*>(c);
	f.addresses.push_back(address);
	return f.write;
}
static bool WriteCommand(void* c, uint32_t command)
{
	auto& f = *static_cast<Fake*>(c);
	f.commands.push_back(command);
	return f.write && f.commandWrite;
}
static void Delay(void* c, uint32_t ms)
{
	static_cast<Fake*>(c)->delayMs += ms;
}
static bool WaitChanged(void* c, uint32_t previous, uint32_t timeout)
{
	auto& f = *static_cast<Fake*>(c);
	assert(previous == 0 && timeout != 0);
	++f.changedWaits;
	return f.changed;
}

static bool LockMailbox(void* c)
{
	auto& f = *static_cast<Fake*>(c);
	++f.lockCalls;
	return f.lockSucceeds;
}
static void UnlockMailbox(void* c)
{
	++static_cast<Fake*>(c)->unlockCalls;
}
static PspV14BootloaderOps MakeOps(Fake& f)
{
	return {&f, ReadAlive, WaitReady, Clear, Copy, Sync, WriteAddress,
		WriteCommand, Delay, WaitChanged, LockMailbox, UnlockMailbox};
}

int main()
{
	uint8_t image[32]{};
	PspV14BootFirmware fw{};
	fw.keyDatabase = {image, 16};
	fw.sysDriver = {image, 8};
	fw.secureOs = {image, 32};

	assert(ValidatePspV14BootFirmware(fw, 0x12000000, 100)
		== PspV14BootStatus::Ok);
	assert(ValidatePspV14BootFirmware(fw, 0x12001000, 100)
		== PspV14BootStatus::InvalidStagingAddress);
	assert(ValidatePspV14BootFirmware(fw, 0x12000000, 0)
		== PspV14BootStatus::InvalidArgument);
	PspV14BootFirmware invalidPair = fw;
	invalidPair.sysDriver.data = nullptr;
	assert(ValidatePspV14BootFirmware(invalidPair, 0x12000000, 100)
		== PspV14BootStatus::InvalidFirmwareSize);

	Fake fake;
	auto ops = MakeOps(fake);
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, ops)
		== PspV14BootStatus::Ok);
	assert((fake.commands == std::vector<uint32_t>{
		kPspV14LoadKeyDatabase, kPspV14LoadSysDriver, kPspV14LoadSecureOs}));
	assert(fake.addresses.size() == 3 && fake.addresses[0] == 0x120);
	assert(fake.copiedSizes.size() == 3 && fake.clearCalls == 3);
	assert(fake.syncCalls == 3);
	assert(fake.readyCalls == 5);
	assert(fake.delayMs == 20 && fake.changedWaits == 1);
	assert(fake.lockCalls == 1 && fake.unlockCalls == 1);

	Fake missingSys;
	PspV14BootFirmware missingSysFirmware = fw;
	missingSysFirmware.sysDriver = {};
	assert(RunPspV14Bootloader(missingSysFirmware, 0x12000000, 100,
		MakeOps(missingSys)) == PspV14BootStatus::InvalidFirmwareSize);
	assert(missingSys.commands.empty());

	Fake lockFailure;
	lockFailure.lockSucceeds = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100,
		MakeOps(lockFailure)) == PspV14BootStatus::IoError);
	assert(lockFailure.commands.empty() && lockFailure.unlockCalls == 0);

	Fake alive;
	alive.aliveValue = 1;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(alive))
		== PspV14BootStatus::AlreadyRunning);
	assert(alive.commands.empty());

	Fake timeout;
	timeout.ready = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(timeout))
		== PspV14BootStatus::Timeout);
	assert(timeout.commands.empty());

	Fake badAddress;
	assert(RunPspV14Bootloader(fw, 0x12001000, 100, MakeOps(badAddress))
		== PspV14BootStatus::InvalidStagingAddress);

	Fake tooLarge;
	fw.secureOs.size = kPspV14StagingBufferSize + 1;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(tooLarge))
		== PspV14BootStatus::InvalidFirmwareSize);
	assert(tooLarge.commands.empty() && tooLarge.copiedSizes.empty());
	fw.secureOs.size = 32;

	Fake badClear;
	badClear.clear = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(badClear))
		== PspV14BootStatus::IoError);
	assert(badClear.copiedSizes.empty());

	Fake badCopy;
	badCopy.copy = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(badCopy))
		== PspV14BootStatus::IoError);

	Fake badSync;
	badSync.sync = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(badSync))
		== PspV14BootStatus::IoError);
	assert(badSync.copiedSizes.size() == 1 && badSync.commands.empty());

	Fake badWait;
	badWait.changed = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100, MakeOps(badWait))
		== PspV14BootStatus::RecoveryRequired);
	assert(badWait.commands.back() == kPspV14LoadSecureOs);

	Fake componentTimeout;
	componentTimeout.failReadyCall = 2;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100,
		MakeOps(componentTimeout)) == PspV14BootStatus::RecoveryRequired);
	assert(componentTimeout.commands.size() == 1);

	Fake commandWriteFailure;
	commandWriteFailure.commandWrite = false;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100,
		MakeOps(commandWriteFailure)) == PspV14BootStatus::RecoveryRequired);

	// Once an earlier firmware component was accepted, a later pre-command
	// timeout is not safe to retry merely because SOS is not alive yet.
	Fake laterComponentTimeout;
	laterComponentTimeout.failReadyCall = 3;
	assert(RunPspV14Bootloader(fw, 0x12000000, 100,
		MakeOps(laterComponentTimeout)) == PspV14BootStatus::RecoveryRequired);
	assert(laterComponentTimeout.commands.size() == 1);
	assert(laterComponentTimeout.commands[0] == kPspV14LoadKeyDatabase);

	Fake excessiveTimeout;
	assert(RunPspV14Bootloader(fw, 0x12000000,
		kPspV14MaximumBootTimeoutMs + 1, MakeOps(excessiveTimeout))
		== PspV14BootStatus::InvalidArgument);
	assert(excessiveTimeout.commands.empty());
	return 0;
}
