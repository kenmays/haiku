/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable DisplayPort AUX protocol layer. The DCN401 backend implements
 * only the hardware-specific Transfer() and delay operations.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DP_AUX_H
#define HAIKU_AMDGPU_RDNA4_DP_AUX_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const size_t kDpAuxMaxPayload = 16;
static const uint8_t kDpAuxI2cWrite = 0x0;
static const uint8_t kDpAuxI2cRead = 0x1;
static const uint8_t kDpAuxI2cWriteStatusUpdate = 0x2;
static const uint8_t kDpAuxI2cMot = 0x4;
static const uint8_t kDpAuxNativeWrite = 0x8;
static const uint8_t kDpAuxNativeRead = 0x9;

static const uint8_t kDpAuxNativeReplyMask = 0x03;
static const uint8_t kDpAuxNativeReplyAck = 0x00;
static const uint8_t kDpAuxNativeReplyNack = 0x01;
static const uint8_t kDpAuxNativeReplyDefer = 0x02;
static const uint8_t kDpAuxI2cReplyMask = 0x0c;
static const uint8_t kDpAuxI2cReplyAck = 0x00;
static const uint8_t kDpAuxI2cReplyNack = 0x04;
static const uint8_t kDpAuxI2cReplyDefer = 0x08;

struct DpAuxMessage {
	uint8_t request;
	uint32_t address;
	uint8_t* buffer;
	size_t size;
	uint8_t reply;
	size_t transferred;
};

class DpAuxBackend {
public:
	virtual ~DpAuxBackend() {}
	virtual int32_t Transfer(DpAuxMessage& message) = 0;
	virtual void DelayMicroseconds(uint32_t delay) = 0;
};

enum class DpAuxStatus : uint8_t {
	Ok,
	InvalidArgument,
	TransportError,
	NativeNack,
	I2cNack,
	RetryLimit,
	ShortTransfer,
	BadEdidChecksum,
	BufferTooSmall
};

class DpAuxChannel {
public:
	explicit DpAuxChannel(DpAuxBackend& backend);

	DpAuxStatus NativeRead(uint32_t address, uint8_t* buffer, size_t size);
	DpAuxStatus NativeWrite(uint32_t address, const uint8_t* buffer,
		size_t size);
	DpAuxStatus I2cWrite(uint8_t address, const uint8_t* buffer,
		size_t size, bool more);
	DpAuxStatus I2cRead(uint8_t address, uint8_t* buffer, size_t size,
		bool more);
	DpAuxStatus ReadEdidBlock(uint8_t blockNumber, uint8_t block[128]);
	DpAuxStatus ReadEdid(uint8_t* buffer, size_t capacity,
		size_t* bytesRequired);
	void DelayMicroseconds(uint32_t delay);

private:
	DpAuxStatus TransferNative(uint8_t request, uint32_t address,
		uint8_t* buffer, size_t size);
	DpAuxStatus TransferI2c(uint8_t request, uint8_t address,
		uint8_t* buffer, size_t size);
	DpAuxStatus StopI2c(uint8_t address);

	DpAuxBackend& fBackend;
};

} // namespace amdgpu_rdna4

#endif
