#include "../kernel/psp_firmware_handoff.h"
#include "../kernel/psp_firmware.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <vector>

using namespace amd::rdna4;

static void Write16(std::vector<uint8_t>& b, size_t o, uint16_t v)
{
	b[o] = v & 0xff; b[o + 1] = v >> 8;
}
static void Write32(std::vector<uint8_t>& b, size_t o, uint32_t v)
{
	for (int i = 0; i < 4; ++i) b[o + i] = (v >> (i * 8)) & 0xff;
}
static std::vector<uint8_t> MakeBlob(bool ta)
{
	// Small common-header 1.0 fixture with one legacy descriptor.
	std::vector<uint8_t> b(64, 0);
	Write32(b, 0, b.size()); Write32(b, 4, 44);
	Write16(b, 8, 1); Write16(b, 10, 0);
	Write16(b, 12, 14); Write16(b, 14, 0);
	Write32(b, 20, 20); Write32(b, 24, 44);
	Write32(b, 32, 1); Write32(b, 36, 0); Write32(b, 40, 20);
	if (ta) {
		// TA v1 requires its five descriptors and 92-byte header; this fixture
		// is intentionally not used for valid TA validation.
	}
	return b;
}

int main()
{
	std::vector<uint8_t> sos = MakeBlob(false);
	// Use the smallest valid TA v1 layout from the parser's structural rules.
	std::vector<uint8_t> ta(112, 0);
	Write32(ta, 0, ta.size()); Write32(ta, 4, 92);
	Write16(ta, 8, 1); Write16(ta, 10, 0);
	Write16(ta, 12, 14); Write16(ta, 14, 0);
	Write32(ta, 20, 20); Write32(ta, 24, 92);
	for (uint32_t i = 0; i < 5; ++i) {
		Write32(ta, 32 + i * 12, i + 1);
		Write32(ta, 36 + i * 12, 0);
		Write32(ta, 40 + i * 12, i == 0 ? 20 : 0);
	}
	std::vector<uint8_t> request(sizeof(PspFirmwareHandoffRequest)
		+ sos.size() + ta.size(), 0);
	auto* h = reinterpret_cast<PspFirmwareHandoffRequest*>(request.data());
	h->magic = kPspFirmwareHandoffMagic;
	h->totalSize = request.size();
	h->version = kPspFirmwareHandoffVersion;
	h->headerSize = sizeof(*h);
	h->sosOffset = sizeof(*h);
	h->sosSize = sos.size();
	h->taOffset = sizeof(*h) + sos.size();
	h->taSize = ta.size();
	memcpy(request.data() + h->sosOffset, sos.data(), sos.size());
	memcpy(request.data() + h->taOffset, ta.data(), ta.size());

	PspFirmwareHandoffView view{};
	assert(ValidatePspFirmwareHandoff(request.data(), request.size(), &view)
		== PspFirmwareHandoffStatus::Ok);
	assert(view.sosSize == sos.size() && view.taSize == ta.size());
	assert(view.sosData == request.data() + h->sosOffset);

	// The explicit kicker bit is carried through to the device-side exact
	// IP-revision selector; unknown flag bits remain rejected.
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->flags
		= kPspFirmwareHandoffFlagKicker;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::Ok);
	assert(view.kickerFirmware);

	// The ABI validator must not require the caller's byte buffer to be
	// naturally aligned.
	std::vector<uint8_t> unaligned(request.size() + 1, 0);
	memcpy(unaligned.data() + 1, request.data(), request.size());
	assert(ValidatePspFirmwareHandoff(unaligned.data() + 1,
		request.size(), &view) == PspFirmwareHandoffStatus::Ok);
	assert(view.sosData == unaligned.data() + 1 + h->sosOffset);

	assert(ValidatePspFirmwareHandoff(nullptr, request.size(), &view)
		== PspFirmwareHandoffStatus::NullBuffer);
	assert(ValidatePspFirmwareHandoff(request.data(), 4, &view)
		== PspFirmwareHandoffStatus::Truncated);
	assert(view.sosData == nullptr && view.sosSize == 0
		&& view.taData == nullptr && view.taSize == 0);

	auto bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->magic = 0;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::BadMagic);
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->version = 2;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::UnsupportedVersion);
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->totalSize--;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::InvalidHeader);
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->flags = 2;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::InvalidFlags);
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->taOffset
		= h->sosOffset + 1;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::OverlappingBlobs);
	bad = request;
	reinterpret_cast<PspFirmwareHandoffRequest*>(bad.data())->sosOffset
		= bad.size() - 1;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::InvalidRange);
	bad = request;
	bad[h->sosOffset + 4] ^= 1;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::InvalidSos);
	bad = request;
	bad[h->taOffset + 4] ^= 1;
	assert(ValidatePspFirmwareHandoff(bad.data(), bad.size(), &view)
		== PspFirmwareHandoffStatus::InvalidTa);
	return 0;
}
