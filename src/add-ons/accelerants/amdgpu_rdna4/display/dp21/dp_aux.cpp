#include "dp_aux.h"

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kDpcdAddressLimit = 0x100000;
static const uint8_t kEdidI2cAddress = 0x50;
static const uint8_t kEdidSegmentI2cAddress = 0x30;
static const uint32_t kMaxRetries = 7;
static const uint32_t kRetryDelayUs = 400;
static const size_t kEdidBlockBytes = 128;

static bool
IsValidBuffer(const uint8_t* buffer, size_t size)
{
	return size <= kDpAuxMaxPayload && (size == 0 || buffer != nullptr);
}

static bool
HasValidEdidChecksum(const uint8_t* block)
{
	uint8_t sum = 0;
	for (size_t i = 0; i < 128; ++i)
		sum += block[i];
	return sum == 0;
}

} // anonymous namespace


DpAuxChannel::DpAuxChannel(DpAuxBackend& backend)
	:
	fBackend(backend)
{
}


DpAuxStatus
DpAuxChannel::TransferNative(uint8_t request, uint32_t address,
	uint8_t* buffer, size_t size)
{
	if (address >= kDpcdAddressLimit || !IsValidBuffer(buffer, size))
		return DpAuxStatus::InvalidArgument;

	for (uint32_t retry = 0; retry <= kMaxRetries; ++retry) {
		DpAuxMessage message = {request, address, buffer, size, 0, 0};
		if (fBackend.Transfer(message) != 0)
			return DpAuxStatus::TransportError;

		switch (message.reply & kDpAuxNativeReplyMask) {
			case kDpAuxNativeReplyAck:
				return message.transferred == size
					? DpAuxStatus::Ok : DpAuxStatus::ShortTransfer;
			case kDpAuxNativeReplyNack:
				return DpAuxStatus::NativeNack;
			case kDpAuxNativeReplyDefer:
				if (retry == kMaxRetries)
					return DpAuxStatus::RetryLimit;
				fBackend.DelayMicroseconds(kRetryDelayUs);
				break;
			default:
				return DpAuxStatus::TransportError;
		}
	}

	return DpAuxStatus::RetryLimit;
}


DpAuxStatus
DpAuxChannel::TransferI2c(uint8_t request, uint8_t address,
	uint8_t* buffer, size_t size)
{
	if (address > 0x7f || !IsValidBuffer(buffer, size))
		return DpAuxStatus::InvalidArgument;

	uint8_t currentRequest = request;
	for (uint32_t retry = 0; retry <= kMaxRetries; ++retry) {
		DpAuxMessage message = {currentRequest, address, buffer, size, 0, 0};
		if (fBackend.Transfer(message) != 0)
			return DpAuxStatus::TransportError;

		const uint8_t nativeReply = message.reply
			& kDpAuxNativeReplyMask;
		if (nativeReply == kDpAuxNativeReplyDefer) {
			if (retry == kMaxRetries)
				return DpAuxStatus::RetryLimit;
			fBackend.DelayMicroseconds(kRetryDelayUs);
			continue;
		}
		if (nativeReply == kDpAuxNativeReplyNack)
			return DpAuxStatus::NativeNack;
		if (nativeReply != kDpAuxNativeReplyAck)
			return DpAuxStatus::TransportError;

		const uint8_t i2cReply = message.reply & kDpAuxI2cReplyMask;
		if (i2cReply == kDpAuxI2cReplyNack)
			return DpAuxStatus::I2cNack;
		if (i2cReply == kDpAuxI2cReplyDefer) {
			if (retry == kMaxRetries)
				return DpAuxStatus::RetryLimit;
			// A deferred I2C write must be drained with WRITE_STATUS_UPDATE.
			if ((currentRequest & 0x03) == kDpAuxI2cWrite) {
				currentRequest = (currentRequest & kDpAuxI2cMot)
					| kDpAuxI2cWriteStatusUpdate;
			}
			fBackend.DelayMicroseconds(kRetryDelayUs);
			continue;
		}
		if (i2cReply != kDpAuxI2cReplyAck)
			return DpAuxStatus::TransportError;

		return message.transferred == size
			? DpAuxStatus::Ok : DpAuxStatus::ShortTransfer;
	}

	return DpAuxStatus::RetryLimit;
}


DpAuxStatus
DpAuxChannel::NativeRead(uint32_t address, uint8_t* buffer, size_t size)
{
	if (size == 0 || buffer == nullptr || address >= kDpcdAddressLimit
		|| size > kDpcdAddressLimit - address) {
		return DpAuxStatus::InvalidArgument;
	}

	for (size_t offset = 0; offset < size;) {
		const size_t chunk = size - offset < kDpAuxMaxPayload
			? size - offset : kDpAuxMaxPayload;
		DpAuxStatus status = TransferNative(kDpAuxNativeRead,
			address + (uint32_t)offset, buffer + offset, chunk);
		if (status != DpAuxStatus::Ok)
			return status;
		offset += chunk;
	}
	return DpAuxStatus::Ok;
}


DpAuxStatus
DpAuxChannel::NativeWrite(uint32_t address, const uint8_t* buffer,
	size_t size)
{
	if (size == 0 || buffer == nullptr || address >= kDpcdAddressLimit
		|| size > kDpcdAddressLimit - address) {
		return DpAuxStatus::InvalidArgument;
	}

	for (size_t offset = 0; offset < size;) {
		const size_t chunk = size - offset < kDpAuxMaxPayload
			? size - offset : kDpAuxMaxPayload;
		DpAuxStatus status = TransferNative(kDpAuxNativeWrite,
			address + (uint32_t)offset,
			const_cast<uint8_t*>(buffer + offset), chunk);
		if (status != DpAuxStatus::Ok)
			return status;
		offset += chunk;
	}
	return DpAuxStatus::Ok;
}


DpAuxStatus
DpAuxChannel::I2cWrite(uint8_t address, const uint8_t* buffer,
	size_t size, bool more)
{
	if (size == 0 || buffer == nullptr)
		return DpAuxStatus::InvalidArgument;

	DpAuxStatus startStatus = TransferI2c(kDpAuxI2cWrite
		| kDpAuxI2cMot, address, nullptr, 0);
	if (startStatus != DpAuxStatus::Ok)
		return startStatus;

	for (size_t offset = 0; offset < size;) {
		const size_t chunk = size - offset < kDpAuxMaxPayload
			? size - offset : kDpAuxMaxPayload;
		const bool mot = more || offset + chunk < size;
		const uint8_t request = kDpAuxI2cWrite
			| (mot ? kDpAuxI2cMot : 0);
		DpAuxStatus status = TransferI2c(request, address,
			const_cast<uint8_t*>(buffer + offset), chunk);
		if (status != DpAuxStatus::Ok)
			return status;
		offset += chunk;
	}
	return DpAuxStatus::Ok;
}


DpAuxStatus
DpAuxChannel::I2cRead(uint8_t address, uint8_t* buffer, size_t size,
	bool more)
{
	if (size == 0 || buffer == nullptr)
		return DpAuxStatus::InvalidArgument;

	DpAuxStatus startStatus = TransferI2c(kDpAuxI2cRead
		| kDpAuxI2cMot, address, nullptr, 0);
	if (startStatus != DpAuxStatus::Ok)
		return startStatus;

	for (size_t offset = 0; offset < size;) {
		const size_t chunk = size - offset < kDpAuxMaxPayload
			? size - offset : kDpAuxMaxPayload;
		const bool mot = more || offset + chunk < size;
		const uint8_t request = kDpAuxI2cRead
			| (mot ? kDpAuxI2cMot : 0);
		DpAuxStatus status = TransferI2c(request, address,
			buffer + offset, chunk);
		if (status != DpAuxStatus::Ok)
			return status;
		offset += chunk;
	}
	return DpAuxStatus::Ok;
}


DpAuxStatus
DpAuxChannel::StopI2c(uint8_t address)
{
	return TransferI2c(kDpAuxI2cWrite, address, nullptr, 0);
}


DpAuxStatus
DpAuxChannel::ReadEdidBlock(uint8_t blockNumber, uint8_t block[128])
{
	if (block == nullptr)
		return DpAuxStatus::InvalidArgument;

	const uint8_t segment = blockNumber / 2;
	const uint8_t offset = (blockNumber & 1) ? 0x80 : 0x00;
	DpAuxStatus status;

	// Always program the E-DDC segment pointer. In particular, explicitly
	// restore segment zero after reading an extension in a later segment;
	// otherwise a subsequent base/early-block read can address the wrong
	// 128-byte window on sinks that retain the segment pointer.
	status = I2cWrite(kEdidSegmentI2cAddress, &segment, 1, true);
	if (status != DpAuxStatus::Ok) {
		(void)StopI2c(kEdidSegmentI2cAddress);
		return status;
	}

	status = I2cWrite(kEdidI2cAddress, &offset, 1, true);
	if (status == DpAuxStatus::Ok)
		status = I2cRead(kEdidI2cAddress, block, 128, false);

	if (status != DpAuxStatus::Ok) {
		(void)StopI2c(kEdidI2cAddress);
		return status;
	}

	return HasValidEdidChecksum(block)
		? DpAuxStatus::Ok : DpAuxStatus::BadEdidChecksum;
}

DpAuxStatus
DpAuxChannel::ReadEdid(uint8_t* buffer, size_t capacity,
	size_t* bytesRequired)
{
	if (buffer == nullptr || bytesRequired == nullptr)
		return DpAuxStatus::InvalidArgument;

	*bytesRequired = kEdidBlockBytes;
	if (capacity < kEdidBlockBytes)
		return DpAuxStatus::BufferTooSmall;

	DpAuxStatus status = ReadEdidBlock(0, buffer);
	if (status != DpAuxStatus::Ok)
		return status;

	const size_t blockCount = (size_t)buffer[126] + 1;
	const size_t requiredBytes = blockCount * kEdidBlockBytes;
	*bytesRequired = requiredBytes;
	if (capacity < requiredBytes)
		return DpAuxStatus::BufferTooSmall;

	for (size_t blockIndex = 1; blockIndex < blockCount; ++blockIndex) {
		status = ReadEdidBlock((uint8_t)blockIndex,
			buffer + blockIndex * kEdidBlockBytes);
		if (status != DpAuxStatus::Ok)
			return status;
	}

	return DpAuxStatus::Ok;
}

} // namespace amdgpu_rdna4
