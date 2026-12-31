#include "psp_firmware_handoff.h"

#include "psp_firmware.h"

#include <string.h>

namespace amd::rdna4 {
namespace {

bool
RangeFits(size_t offset, size_t size, size_t limit)
{
	return offset <= limit && size <= limit - offset;
}

bool
RangesOverlap(size_t aOffset, size_t aSize, size_t bOffset, size_t bSize)
{
	return aOffset < bOffset + bSize && bOffset < aOffset + aSize;
}

} // namespace


PspFirmwareHandoffStatus
ValidatePspFirmwareHandoff(const void* buffer, size_t bufferSize,
	PspFirmwareHandoffView* view)
{
	if (view != nullptr) {
		view->sosData = nullptr;
		view->sosSize = 0;
		view->taData = nullptr;
		view->taSize = 0;
	}
	if (buffer == nullptr || view == nullptr)
		return PspFirmwareHandoffStatus::NullBuffer;
	if (bufferSize < sizeof(PspFirmwareHandoffRequest))
		return PspFirmwareHandoffStatus::Truncated;
	if (bufferSize > kPspFirmwareHandoffMaxRequestSize)
		return PspFirmwareHandoffStatus::InvalidRange;

	// The ioctl buffer is byte-oriented and is not required to be naturally
	// aligned. Copy the fixed header before reading any fields.
	PspFirmwareHandoffRequest header;
	memcpy(&header, buffer, sizeof(header));
	const PspFirmwareHandoffRequest* request = &header;
	if (request->magic != kPspFirmwareHandoffMagic)
		return PspFirmwareHandoffStatus::BadMagic;
	if (request->version != kPspFirmwareHandoffVersion)
		return PspFirmwareHandoffStatus::UnsupportedVersion;
	if (request->headerSize != sizeof(PspFirmwareHandoffRequest)
		|| request->totalSize != bufferSize)
		return PspFirmwareHandoffStatus::InvalidHeader;
	if ((request->flags & ~kPspFirmwareHandoffFlagKicker) != 0)
		return PspFirmwareHandoffStatus::InvalidFlags;
	if (request->sosSize == 0 || request->taSize == 0
		|| request->sosSize > kPspFirmwareHandoffMaxBlobSize
		|| request->taSize > kPspFirmwareHandoffMaxBlobSize)
		return PspFirmwareHandoffStatus::InvalidRange;

	const size_t headerSize = request->headerSize;
	if (request->sosOffset < headerSize || request->taOffset < headerSize
		|| !RangeFits(request->sosOffset, request->sosSize, bufferSize)
		|| !RangeFits(request->taOffset, request->taSize, bufferSize)) {
		return PspFirmwareHandoffStatus::InvalidRange;
	}
	if (RangesOverlap(request->sosOffset, request->sosSize,
			request->taOffset, request->taSize)) {
		return PspFirmwareHandoffStatus::OverlappingBlobs;
	}

	const auto* bytes = static_cast<const uint8_t*>(buffer);
	const uint8_t* sos = bytes + request->sosOffset;
	const uint8_t* ta = bytes + request->taOffset;
	if (ValidatePspV14Sos(sos, request->sosSize, nullptr)
		!= PspFirmwareStatus::Ok) {
		return PspFirmwareHandoffStatus::InvalidSos;
	}
	PspFirmwareStatus taStatus = ValidatePspV14Ta(ta, request->taSize, nullptr);
	if (taStatus != PspFirmwareStatus::Ok)
		taStatus = ValidatePspV14TaV2(ta, request->taSize, nullptr);
	if (taStatus != PspFirmwareStatus::Ok)
		return PspFirmwareHandoffStatus::InvalidTa;

	PspFirmwareHandoffView result = {sos, request->sosSize,
		ta, request->taSize,
		(request->flags & kPspFirmwareHandoffFlagKicker) != 0};
	*view = result;
	return PspFirmwareHandoffStatus::Ok;
}

} // namespace amd::rdna4
