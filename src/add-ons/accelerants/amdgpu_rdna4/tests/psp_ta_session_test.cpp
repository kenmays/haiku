#include "../kernel/psp_ta_session.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace amd::rdna4;

struct FakeTransport {
	bool failTransport = false;
	uint32_t responseStatus = 0;
	uint32_t responseSession = 0x1234;
	std::vector<uint32_t> commandIds;
};

static uint32_t ReadLe32(const uint8_t* bytes, size_t offset)
{
	return static_cast<uint32_t>(bytes[offset])
		| (static_cast<uint32_t>(bytes[offset + 1]) << 8)
		| (static_cast<uint32_t>(bytes[offset + 2]) << 16)
		| (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

static void WriteLe32(uint8_t* bytes, size_t offset, uint32_t value)
{
	bytes[offset] = static_cast<uint8_t>(value);
	bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
	bytes[offset + 2] = static_cast<uint8_t>(value >> 16);
	bytes[offset + 3] = static_cast<uint8_t>(value >> 24);
}

static bool SubmitAndWait(void* context, PspV14GfxCommandBuffer* command,
	uint32_t timeoutMs)
{
	auto& fake = *static_cast<FakeTransport*>(context);
	assert(timeoutMs != 0);
	if (fake.failTransport || command == nullptr)
		return false;
	fake.commandIds.push_back(ReadLe32(command->bytes, 8));
	WriteLe32(command->bytes, 864, fake.responseStatus);
	WriteLe32(command->bytes, 868, fake.responseSession);
	return true;
}

int main()
{
	FakeTransport fake;
	PspV14TaCommandTransport transport{&fake, 1000, SubmitAndWait};
	PspV14TaSession session;
	assert(!session.IsLoaded() && session.SessionId() == 0);
	assert(session.Invoke(0x10, transport)
		== PspV14TaSessionStatus::InvalidState);
	assert(session.Unload(transport)
		== PspV14TaSessionStatus::InvalidState);

	assert(session.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::Ok);
	assert(session.IsLoaded() && session.SessionId() == 0x1234);
	assert(fake.commandIds.back() == 1);
	assert(session.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::InvalidState);

	fake.responseSession = 0;
	assert(session.Invoke(0x55, transport) == PspV14TaSessionStatus::Ok);
	assert(fake.commandIds.back() == 3);
	assert(session.IsLoaded() && session.SessionId() == 0x1234);

	fake.responseStatus = 0xdead;
	assert(session.Invoke(0x56, transport)
		== PspV14TaSessionStatus::PspCommandFailed);
	assert(session.IsLoaded());
	assert(session.Unload(transport)
		== PspV14TaSessionStatus::PspCommandFailed);
	assert(session.IsLoaded());

	fake.responseStatus = 0;
	fake.failTransport = true;
	assert(session.Invoke(0x57, transport)
		== PspV14TaSessionStatus::TransportError);
	assert(session.IsLoaded());
	assert(session.Unload(transport)
		== PspV14TaSessionStatus::TransportError);
	assert(session.IsLoaded());

	fake.failTransport = false;
	assert(session.Unload(transport) == PspV14TaSessionStatus::Ok);
	assert(!session.IsLoaded() && session.SessionId() == 0);
	assert(fake.commandIds.back() == 2);
	assert(session.Unload(transport)
		== PspV14TaSessionStatus::InvalidState);

	PspV14TaSession failedLoad;
	fake.failTransport = true;
	assert(failedLoad.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::TransportError);
	assert(!failedLoad.IsLoaded());
	fake.failTransport = false;
	fake.responseStatus = 1;
	assert(failedLoad.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::PspCommandFailed);
	assert(!failedLoad.IsLoaded());
	fake.responseStatus = 0;
	fake.responseSession = 0;
	assert(failedLoad.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::InvalidResponse);
	assert(!failedLoad.IsLoaded());

	PspV14TaSession invalid;
	PspV14TaCommandTransport noTransport{nullptr, 1000, nullptr};
	PspV14TaCommandTransport noTimeout{&fake, 0, SubmitAndWait};
	assert(invalid.Load(0x1000, 0x2000, 0, 0, noTransport)
		== PspV14TaSessionStatus::InvalidArgument);
	assert(invalid.Load(0x1000, 0x2000, 0, 0, noTimeout)
		== PspV14TaSessionStatus::InvalidArgument);
	fake.responseSession = 0x1234;
	PspV14TaSession noTimeoutSession;
	assert(noTimeoutSession.Load(0x1000, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::Ok);
	assert(noTimeoutSession.Invoke(1, noTimeout)
		== PspV14TaSessionStatus::InvalidArgument);
	assert(noTimeoutSession.Unload(noTimeout)
		== PspV14TaSessionStatus::InvalidArgument);
	assert(noTimeoutSession.IsLoaded());
	assert(noTimeoutSession.Unload(transport) == PspV14TaSessionStatus::Ok);

	assert(invalid.Load(0x1001, 0x2000, 0, 0, transport)
		== PspV14TaSessionStatus::InvalidArgument);
	return 0;
}
