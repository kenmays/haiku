#include "../kernel/psp_km_ring_control.h"
#include "../kernel/psp_km_ring.h"
#include "../kernel/psp_platform.h"
#include "../kernel/psp_device_memory.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace amd::rdna4;

struct Fake {
	uint32_t msg64 = kPspV14KmRingReadyMask;
	uint32_t msg67 = 0;
	uint32_t delayTotal = 0;
	bool failRead = false;
	bool failWrite = false;
	std::vector<PspV14KmRingRegister> writes;
	std::vector<uint32_t> values;
};

static bool Read(void* context, PspV14KmRingRegister reg, uint32_t* value)
{
	auto& f = *static_cast<Fake*>(context);
	if (f.failRead || value == nullptr) return false;
	*value = reg == PspV14KmRingRegister::C2pmsg64 ? f.msg64 : f.msg67;
	return true;
}

static bool Write(void* context, PspV14KmRingRegister reg, uint32_t value)
{
	auto& f = *static_cast<Fake*>(context);
	if (f.failWrite) return false;
	f.writes.push_back(reg);
	f.values.push_back(value);
	if (reg == PspV14KmRingRegister::C2pmsg64)
		f.msg64 = kPspV14KmRingReadyMask;
	if (reg == PspV14KmRingRegister::C2pmsg67)
		f.msg67 = value;
	return true;
}

static void Delay(void* context, uint32_t milliseconds)
{
	static_cast<Fake*>(context)->delayTotal += milliseconds;
}

static bool ReadMailbox(void* context, PspV14MailboxRegister reg,
	uint32_t* value)
{
	auto& f = *static_cast<Fake*>(context);
	if (value == nullptr) return false;
	if (reg == PspV14MailboxRegister::C2pmsg64) *value = f.msg64;
	else if (reg == PspV14MailboxRegister::C2pmsg67) *value = f.msg67;
	else *value = 0;
	return true;
}

static bool WriteMailbox(void* context, PspV14MailboxRegister reg,
	uint32_t value)
{
	auto& f = *static_cast<Fake*>(context);
	PspV14KmRingRegister ringRegister;
	switch (reg) {
		case PspV14MailboxRegister::C2pmsg64:
			ringRegister = PspV14KmRingRegister::C2pmsg64;
			// Model the PSP response-ready bit after a create/destroy command.
			f.msg64 = kPspV14KmRingReadyMask;
			break;
		case PspV14MailboxRegister::C2pmsg67:
			ringRegister = PspV14KmRingRegister::C2pmsg67;
			f.msg67 = value;
			break;
		case PspV14MailboxRegister::C2pmsg69:
			ringRegister = PspV14KmRingRegister::C2pmsg69;
			break;
		case PspV14MailboxRegister::C2pmsg70:
			ringRegister = PspV14KmRingRegister::C2pmsg70;
			break;
		case PspV14MailboxRegister::C2pmsg71:
			ringRegister = PspV14KmRingRegister::C2pmsg71;
			break;
		default:
			return false;
	}
	f.writes.push_back(ringRegister);
	f.values.push_back(value);
	return true;
}

static void DelayMailbox(void* context, uint32_t ms)
{
	static_cast<Fake*>(context)->delayTotal += ms;
}

int main()
{
	Fake adaptedFake;
	PspV14MailboxIo mailbox{&adaptedFake, ReadMailbox, WriteMailbox, DelayMailbox, nullptr, nullptr};
	PspV14KmRingControlIo adaptedIo{};
	assert(BuildPspV14KmRingControlIo(&mailbox, &adaptedIo));
	assert(CreatePspV14KmRing(0x1000, kPspV14KmRingSize, 3, adaptedIo)
		== PspV14KmRingControlStatus::Ok);
	assert(adaptedFake.writes.size() == 4);
	assert(adaptedFake.writes[0] == PspV14KmRingRegister::C2pmsg69);
	assert(adaptedFake.values[0] == 0x1000);
	assert(adaptedFake.values[1] == 0);
	assert(adaptedFake.values[2] == kPspV14KmRingSize);
	assert(adaptedFake.values[3] == kPspV14KmRingCreateCommand);
	PspV14KmRingControlIo incomplete{};
	PspV14MailboxIo readOnly{&adaptedFake, ReadMailbox, nullptr, DelayMailbox, nullptr, nullptr};
	assert(!BuildPspV14KmRingControlIo(&readOnly, &incomplete));

	Fake fake;
	PspV14KmRingControlIo io{&fake, Read, Write, Delay};
	assert(CreatePspV14KmRing(0x123456780000ULL, kPspV14KmRingSize,
		5, io) == PspV14KmRingControlStatus::Ok);
	assert(fake.writes.size() == 4);
	assert(fake.writes[0] == PspV14KmRingRegister::C2pmsg69);
	assert(fake.values[0] == 0x56780000U);
	assert(fake.writes[1] == PspV14KmRingRegister::C2pmsg70);
	assert(fake.values[1] == 0x1234U);
	assert(fake.writes[2] == PspV14KmRingRegister::C2pmsg71);
	assert(fake.values[2] == kPspV14KmRingSize);
	assert(fake.writes[3] == PspV14KmRingRegister::C2pmsg64);
	assert(fake.values[3] == kPspV14KmRingCreateCommand);
	assert(fake.delayTotal == 20);

	uint32_t writePointer = 0;
	fake.msg67 = 1008;
	assert(ReadPspV14KmRingWritePointer(io, &writePointer)
		== PspV14KmRingControlStatus::Ok);
	assert(writePointer == 1008);
	assert(WritePspV14KmRingWritePointer(io, 16, kPspV14KmRingSize)
		== PspV14KmRingControlStatus::Ok);
	assert(fake.msg67 == 16);
	assert(WritePspV14KmRingWritePointer(io, 1, kPspV14KmRingSize)
		== PspV14KmRingControlStatus::InvalidArgument);
	assert(ReadPspV14KmRingWritePointer(io, nullptr)
		== PspV14KmRingControlStatus::InvalidArgument);

	assert(DestroyPspV14KmRing(5, io) == PspV14KmRingControlStatus::Ok);
	assert(fake.writes.back() == PspV14KmRingRegister::C2pmsg64);
	assert(fake.values.back() == kPspV14KmRingDestroyCommand);
	assert(fake.delayTotal == 40);

	assert(CreatePspV14KmRing(0, kPspV14KmRingSize, 5, io)
		== PspV14KmRingControlStatus::InvalidAddress);
	assert(CreatePspV14KmRing(0x1001, kPspV14KmRingSize, 5, io)
		== PspV14KmRingControlStatus::InvalidAddress);
	assert(CreatePspV14KmRing(UINT64_MAX & ~0xfffULL,
		kPspV14KmRingSize, 5, io) == PspV14KmRingControlStatus::Ok);
	assert(CreatePspV14KmRing(0x1000, 2048, 5, io)
		== PspV14KmRingControlStatus::InvalidSize);
	assert(CreatePspV14KmRing(0x1000, kPspV14KmRingSize, 0, io)
		== PspV14KmRingControlStatus::InvalidArgument);

	Fake timeout;
	timeout.msg64 = 0;
	PspV14KmRingControlIo timeoutIo{&timeout, Read, Write, Delay};
	assert(CreatePspV14KmRing(0x1000, kPspV14KmRingSize, 3, timeoutIo)
		== PspV14KmRingControlStatus::Timeout);
	assert(timeout.writes.empty() && timeout.delayTotal == 3);

	Fake failed;
	failed.failRead = true;
	PspV14KmRingControlIo failedIo{&failed, Read, Write, Delay};
	assert(CreatePspV14KmRing(0x1000, kPspV14KmRingSize, 3, failedIo)
		== PspV14KmRingControlStatus::IoError);
	failed.failRead = false;
	failed.failWrite = true;
	assert(CreatePspV14KmRing(0x1000, kPspV14KmRingSize, 3, failedIo)
		== PspV14KmRingControlStatus::IoError);
	assert(DestroyPspV14KmRing(3, failedIo)
		== PspV14KmRingControlStatus::IoError);
	return 0;
}
