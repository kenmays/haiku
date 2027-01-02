#include "../kernel/psp_platform.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace amd::rdna4;

struct Fake {
	uint32_t msg35 = kPspV14C2pmsg35Ready;
	uint32_t msg81 = 0;
	uint32_t msg64 = kPspV14C2pmsg35Ready;
	uint32_t msg67 = 16;
	uint32_t delayTotal = 0;
	uint32_t clearCalls = 0;
	uint32_t copyCalls = 0;
	uint32_t syncCalls = 0;
	bool failRead = false;
	bool failWrite = false;
	std::vector<PspV14MailboxRegister> reads;
	std::vector<PspV14MailboxRegister> writes;
	std::vector<uint32_t> writeValues;
	uint32_t lockCalls = 0;
	uint32_t unlockCalls = 0;
	bool lockSucceeds = true;
};

static bool Read(void* context, PspV14MailboxRegister reg, uint32_t* value)
{
	auto& f = *static_cast<Fake*>(context);
	if (f.failRead || value == nullptr) return false;
	f.reads.push_back(reg);
	switch (reg) {
		case PspV14MailboxRegister::C2pmsg35: *value = f.msg35; break;
		case PspV14MailboxRegister::C2pmsg64: *value = f.msg64; break;
		case PspV14MailboxRegister::C2pmsg67: *value = f.msg67; break;
		case PspV14MailboxRegister::C2pmsg81: *value = f.msg81; break;
		default: *value = 0; break;
	}
	return true;
}
static bool Write(void* context, PspV14MailboxRegister reg, uint32_t value)
{
	auto& f = *static_cast<Fake*>(context);
	if (f.failWrite) return false;
	f.writes.push_back(reg);
	f.writeValues.push_back(value);
	return true;
}
static void Delay(void* context, uint32_t ms)
{
	static_cast<Fake*>(context)->delayTotal += ms;
}
static bool Lock(void* context)
{
	auto& f = *static_cast<Fake*>(context);
	++f.lockCalls;
	return f.lockSucceeds;
}
static void Unlock(void* context)
{
	++static_cast<Fake*>(context)->unlockCalls;
}
static bool Clear(void* context)
{
	++static_cast<Fake*>(context)->clearCalls;
	return true;
}
static bool Copy(void* context, const uint8_t*, uint32_t)
{
	++static_cast<Fake*>(context)->copyCalls;
	return true;
}
static bool Sync(void* context)
{
	++static_cast<Fake*>(context)->syncCalls;
	return true;
}

int main()
{
	// Exercise the read-only MMIO transport against an aligned fake BAR.
	alignas(4) uint8_t fakeBar[0x6000] = {};
	PspV14MmioMailboxReader mmioReader;
	assert(mmioReader.Initialize(fakeBar, sizeof(fakeBar), 0x1000));
	PspV14MailboxIo mmioIo = mmioReader.Io();
	assert(mmioIo.readRegister != nullptr);
	assert(mmioIo.writeRegister == nullptr);
	assert(mmioIo.delayMilliseconds == nullptr);
	const size_t msg35Offset = (0x1000 + 0x63) * 4;
	const size_t msg81Offset = (0x1000 + 0x91) * 4;
	const size_t msg64Offset = (0x1000 + 0x80) * 4;
	const size_t msg67Offset = (0x1000 + 0x83) * 4;
	*reinterpret_cast<uint32_t*>(fakeBar + msg35Offset)
		= kPspV14C2pmsg35Ready;
	*reinterpret_cast<uint32_t*>(fakeBar + msg81Offset) = 0x55aa;
	*reinterpret_cast<uint32_t*>(fakeBar + msg64Offset)
		= kPspV14C2pmsg35Ready;
	*reinterpret_cast<uint32_t*>(fakeBar + msg67Offset) = 32;
	PspV14MailboxSnapshot mmioSnapshot{};
	assert(ReadPspV14MailboxSnapshot(mmioIo, &mmioSnapshot));
	assert(mmioSnapshot.bootloaderReady && mmioSnapshot.secureOsAlive);
	assert(mmioSnapshot.c2pmsg81 == 0x55aa);
	PspV14KmRingMailboxSnapshot mmioRingSnapshot{};
	assert(ReadPspV14KmRingMailboxSnapshot(mmioIo, &mmioRingSnapshot));
	assert(mmioRingSnapshot.ringReady);
	assert(mmioRingSnapshot.writePointerDwords == 32);
	assert(!mmioReader.Initialize(fakeBar, msg81Offset + 3, 0x1000));
	assert(mmioReader.IsInitialized()); // Failed re-init preserves old map.
	mmioReader.Shutdown();
	assert(!mmioReader.IsInitialized());
	assert(!ReadPspV14MailboxSnapshot(mmioReader.Io(), &mmioSnapshot));

	Fake fake;
	PspV14PlatformContext context{};
	context.stagingContext = &fake;
	context.clearStagingBuffer = Clear;
	context.copyToStagingBuffer = Copy;
	context.syncStagingBufferForDevice = Sync;
	context.mailbox = {&fake, Read, Write, Delay, Lock, Unlock};

	PspV14BootloaderOps ops{};
	assert(BuildPspV14BootloaderOps(&context, &ops));
	assert(ops.context == &context);

	size_t registerByteOffset = 0;
	assert(GetPspV14MailboxRegisterByteOffset(0x1000,
		PspV14MailboxRegister::C2pmsg35, 0x20000,
		&registerByteOffset));
	assert(registerByteOffset == (0x1000 + 0x63) * 4);
	assert(GetPspV14MailboxRegisterByteOffset(0x1000,
		PspV14MailboxRegister::C2pmsg36, 0x20000,
		&registerByteOffset));
	assert(registerByteOffset == (0x1000 + 0x64) * 4);
	assert(GetPspV14MailboxRegisterByteOffset(0x1000,
		PspV14MailboxRegister::C2pmsg81, 0x20000,
		&registerByteOffset));
	assert(registerByteOffset == (0x1000 + 0x91) * 4);

	const PspV14MailboxRegister ringRegisters[] = {
		PspV14MailboxRegister::C2pmsg64,
		PspV14MailboxRegister::C2pmsg67,
		PspV14MailboxRegister::C2pmsg69,
		PspV14MailboxRegister::C2pmsg70,
		PspV14MailboxRegister::C2pmsg71
	};
	const uint32_t ringIndices[] = {0x80, 0x83, 0x85, 0x86, 0x87};
	for (size_t i = 0; i < 5; ++i) {
		assert(GetPspV14MailboxRegisterByteOffset(0x1000,
			ringRegisters[i], 0x20000, &registerByteOffset));
		assert(registerByteOffset == (0x1000 + ringIndices[i]) * 4);
	}

	registerByteOffset = 0x1234;
	assert(!GetPspV14MailboxRegisterByteOffset(0xffffffff,
		PspV14MailboxRegister::C2pmsg81, SIZE_MAX,
		&registerByteOffset));
	assert(registerByteOffset == 0x1234);
	assert(!GetPspV14MailboxRegisterByteOffset(0x1000,
		PspV14MailboxRegister::C2pmsg35, (0x1000 + 0x63) * 4 + 3,
		&registerByteOffset));
	assert(!GetPspV14MailboxRegisterByteOffset(0x1000,
		static_cast<PspV14MailboxRegister>(99), SIZE_MAX,
		&registerByteOffset));
	assert(!GetPspV14MailboxRegisterByteOffset(0x1000,
		PspV14MailboxRegister::C2pmsg35, SIZE_MAX, nullptr));

	PspV14KmRingMailboxSnapshot ringSnapshot{};
	assert(ReadPspV14KmRingMailboxSnapshot(context.mailbox, &ringSnapshot));
	assert(ringSnapshot.ringReady && ringSnapshot.writePointerDwords == 16);
	PspV14MailboxSnapshot snapshot{};
	assert(ReadPspV14MailboxSnapshot(context.mailbox, &snapshot));
	assert(snapshot.bootloaderReady && !snapshot.secureOsAlive);
	assert(snapshot.c2pmsg35 == kPspV14C2pmsg35Ready);
	assert(snapshot.c2pmsg81 == 0);
	assert(fake.writes.empty());

	uint32_t value = 0;
	assert(ops.readSosSignOfLife(ops.context, &value) && value == 0);
	assert(fake.reads.back() == PspV14MailboxRegister::C2pmsg81);
	assert(ops.waitForBootloaderReady(ops.context, 3));
	assert(fake.reads.back() == PspV14MailboxRegister::C2pmsg35);

	fake.msg35 = 0;
	fake.delayTotal = 0;
	assert(!ops.waitForBootloaderReady(ops.context, 3));
	assert(fake.delayTotal == 3);

	const uint8_t byte = 0;
	assert(ops.clearStagingBuffer(ops.context));
	assert(ops.copyToStagingBuffer(ops.context, &byte, 1));
	assert(ops.syncStagingBufferForDevice(ops.context));
	assert(fake.clearCalls == 1 && fake.copyCalls == 1 && fake.syncCalls == 1);

	assert(ops.writeC2pmsg36(ops.context, 0x123));
	assert(ops.writeC2pmsg35(ops.context, 0x10000));
	assert(fake.writes.size() == 2);
	assert(fake.writes[0] == PspV14MailboxRegister::C2pmsg36);
	assert(fake.writes[1] == PspV14MailboxRegister::C2pmsg35);

	fake.msg81 = 7;
	assert(ops.waitForSosSignOfLifeChange(ops.context, 0, 2));
	assert(!ops.waitForSosSignOfLifeChange(ops.context, 7, 2));
	fake.failRead = true;
	assert(!ops.readSosSignOfLife(ops.context, &value));

	PspV14MailboxSnapshot unchanged{};
	unchanged.c2pmsg35 = 0x1234;
	fake.failRead = true;
	assert(!ReadPspV14MailboxSnapshot(context.mailbox, &unchanged));
	assert(unchanged.c2pmsg35 == 0x1234);

	// A callback table copied by a client must fail closed after the
	// owning platform context is revoked during device shutdown.
	PspV14PlatformContext revoked{};
	PspV14BootloaderOps revokedOps{};
	revoked.stagingContext = &fake;
	revoked.clearStagingBuffer = Clear;
	revoked.copyToStagingBuffer = Copy;
	revoked.syncStagingBufferForDevice = Sync;
	revoked.mailbox = {&fake, Read, Write, Delay, Lock, Unlock};
	assert(BuildPspV14BootloaderOps(&revoked, &revokedOps));
	revoked = {};
	assert(!revokedOps.readSosSignOfLife(revokedOps.context, &value));
	assert(!revokedOps.waitForBootloaderReady(revokedOps.context, 1));
	assert(!revokedOps.clearStagingBuffer(revokedOps.context));
	assert(!revokedOps.copyToStagingBuffer(revokedOps.context, &byte, 1));
	assert(!revokedOps.syncStagingBufferForDevice(revokedOps.context));
	assert(!revokedOps.writeC2pmsg36(revokedOps.context, 0));
	assert(!revokedOps.writeC2pmsg35(revokedOps.context, 0));
	assert(!revokedOps.waitForSosSignOfLifeChange(revokedOps.context, 0, 1));
	assert(!revokedOps.lockMailbox(revokedOps.context));
	revokedOps.unlockMailbox(revokedOps.context);
	revokedOps.delayMilliseconds(revokedOps.context, 1);

	PspV14PlatformContext incomplete{};
	assert(!BuildPspV14BootloaderOps(&incomplete, &ops));
	return 0;
}
