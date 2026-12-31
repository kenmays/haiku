/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Portable HDMI SCDC register access and FRL/TMDS configuration helpers.
 */
#ifndef HAIKU_AMDGPU_RDNA4_SCDC_H
#define HAIKU_AMDGPU_RDNA4_SCDC_H

#include <stddef.h>
#include <stdint.h>

namespace amdgpu_rdna4 {

static const uint8_t kHdmiScdcI2cAddress = 0x54;
static const uint8_t kScdcSinkVersion = 0x01;
static const uint8_t kScdcSourceVersion = 0x02;
static const uint8_t kScdcUpdate0 = 0x10;
static const uint8_t kScdcUpdate1 = 0x11;
static const uint8_t kScdcTmdsConfig = 0x20;
static const uint8_t kScdcScramblerStatus = 0x21;
static const uint8_t kScdcConfig0 = 0x30;
static const uint8_t kScdcConfig1 = 0x31;
static const uint8_t kScdcStatusFlags0 = 0x40;
static const uint8_t kScdcLtpRequest = 0x41;
static const uint8_t kScdcStatusFlags2 = 0x42;

static const uint8_t kScdcTmdsScramblingEnable = 1 << 0;
static const uint8_t kScdcTmdsClockRatio40 = 1 << 1;
static const uint8_t kScdcFrlRateMask = 0x0f;
static const uint8_t kScdcFfeLevelsMask = 0xf0;
static const uint8_t kScdcFltReady = 1 << 6;
static const uint8_t kScdcClockDetect = 1 << 0;
static const uint8_t kScdcChannelLockMask = 0x1e;
static const uint8_t kScdcUpdateSourceTest = 1 << 3;
static const uint8_t kScdcUpdateFrlStart = 1 << 4;
static const uint8_t kScdcUpdateFltUpdate = 1 << 5;
static const uint8_t kScdcDscDecodeFail = 1 << 7;

enum class ScdcFrlRate : uint8_t {
	Off = 0,
	Rate3G3L = 1,
	Rate6G3L = 2,
	Rate6G4L = 3,
	Rate8G4L = 4,
	Rate10G4L = 5,
	Rate12G4L = 6
};

enum class ScdcStatus : uint8_t {
	Ok,
	InvalidArgument,
	TransportError,
	UnsupportedRate
};

class ScdcTransport {
public:
	virtual ~ScdcTransport() {}
	virtual int32_t Read(uint8_t i2cAddress, uint8_t registerAddress,
		uint8_t* buffer, size_t size) = 0;
	virtual int32_t Write(uint8_t i2cAddress, uint8_t registerAddress,
		const uint8_t* buffer, size_t size) = 0;
};

struct ScdcStatusFlags {
	bool clockDetected;
	bool fltReady;
	uint8_t channelLockBits;
	bool dscDecodeFail;
	uint8_t laneTrainingPattern[4];
};

class ScdcChannel {
public:
	explicit ScdcChannel(ScdcTransport& transport);

	ScdcStatus ReadSinkVersion(uint8_t* version);
	ScdcStatus WriteSourceVersion(uint8_t version);
	ScdcStatus ReadUpdateFlags(uint8_t* flags);
	ScdcStatus ClearUpdateFlags(uint8_t flags);
	ScdcStatus ReadLtpRequests(uint8_t laneRequests[4]);
	ScdcStatus ConfigureTmds(bool scrambling, bool clockRatio40);
	ScdcStatus ReadScramblerStatus(bool* detected);
	ScdcStatus ConfigureFrl(ScdcFrlRate rate, uint8_t ffeLevels);
	ScdcStatus ReadFrlStatus(ScdcStatusFlags* status);

private:
	ScdcStatus ReadRegister(uint8_t reg, uint8_t* data, size_t size);
	ScdcStatus WriteRegister(uint8_t reg, const uint8_t* data, size_t size);

	ScdcTransport& fTransport;
};

} // namespace amdgpu_rdna4

#endif
