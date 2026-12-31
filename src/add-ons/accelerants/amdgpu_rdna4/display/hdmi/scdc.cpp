#include "scdc.h"

namespace amdgpu_rdna4 {

ScdcChannel::ScdcChannel(ScdcTransport& transport)
	:
	fTransport(transport)
{
}


ScdcStatus
ScdcChannel::ReadRegister(uint8_t reg, uint8_t* data, size_t size)
{
	if (data == nullptr || size == 0)
		return ScdcStatus::InvalidArgument;
	return fTransport.Read(kHdmiScdcI2cAddress, reg, data, size)
		== (int32_t)size ? ScdcStatus::Ok : ScdcStatus::TransportError;
}


ScdcStatus
ScdcChannel::WriteRegister(uint8_t reg, const uint8_t* data, size_t size)
{
	if (size == 0 || data == nullptr || size > 16)
		return ScdcStatus::InvalidArgument;
	return fTransport.Write(kHdmiScdcI2cAddress, reg, data, size)
		== (int32_t)size ? ScdcStatus::Ok : ScdcStatus::TransportError;
}


ScdcStatus
ScdcChannel::ReadSinkVersion(uint8_t* version)
{
	return ReadRegister(kScdcSinkVersion, version, 1);
}


ScdcStatus
ScdcChannel::WriteSourceVersion(uint8_t version)
{
	return WriteRegister(kScdcSourceVersion, &version, 1);
}


ScdcStatus
ScdcChannel::ReadUpdateFlags(uint8_t* flags)
{
	return ReadRegister(kScdcUpdate0, flags, 1);
}

ScdcStatus
ScdcChannel::ClearUpdateFlags(uint8_t flags)
{
	if (flags == 0)
		return ScdcStatus::Ok;
	return WriteRegister(kScdcUpdate0, &flags, 1);
}


ScdcStatus
ScdcChannel::ReadLtpRequests(uint8_t laneRequests[4])
{
	if (laneRequests == nullptr)
		return ScdcStatus::InvalidArgument;
	uint8_t requests[2] = {};
	ScdcStatus result = ReadRegister(kScdcLtpRequest, requests,
		sizeof(requests));
	if (result != ScdcStatus::Ok)
		return result;
	laneRequests[0] = requests[0] & 0x0f;
	laneRequests[1] = requests[0] >> 4;
	laneRequests[2] = requests[1] & 0x0f;
	laneRequests[3] = requests[1] >> 4;
	return ScdcStatus::Ok;
}



ScdcStatus
ScdcChannel::ConfigureTmds(bool scrambling, bool clockRatio40)
{
	uint8_t config = 0;
	if (scrambling)
		config |= kScdcTmdsScramblingEnable;
	if (clockRatio40)
		config |= kScdcTmdsClockRatio40;
	return WriteRegister(kScdcTmdsConfig, &config, 1);
}


ScdcStatus
ScdcChannel::ReadScramblerStatus(bool* detected)
{
	if (detected == nullptr)
		return ScdcStatus::InvalidArgument;
	uint8_t status = 0;
	ScdcStatus result = ReadRegister(kScdcScramblerStatus, &status, 1);
	if (result == ScdcStatus::Ok)
		*detected = (status & 1) != 0;
	return result;
}


ScdcStatus
ScdcChannel::ConfigureFrl(ScdcFrlRate rate, uint8_t ffeLevels)
{
	const uint8_t rateCode = (uint8_t)rate;
	if (rateCode > (uint8_t)ScdcFrlRate::Rate12G4L || ffeLevels > 0x0f)
		return ScdcStatus::UnsupportedRate;
	const uint8_t config = (uint8_t)(rateCode
		| ((ffeLevels << 4) & kScdcFfeLevelsMask));
	return WriteRegister(kScdcConfig1, &config, 1);
}


ScdcStatus
ScdcChannel::ReadFrlStatus(ScdcStatusFlags* status)
{
	if (status == nullptr)
		return ScdcStatus::InvalidArgument;
	uint8_t flags[3] = {};
	ScdcStatus result = ReadRegister(kScdcStatusFlags0, flags, sizeof(flags));
	if (result != ScdcStatus::Ok)
		return result;

	ScdcStatusFlags decoded = {};
	decoded.clockDetected = (flags[0] & kScdcClockDetect) != 0;
	decoded.fltReady = (flags[0] & kScdcFltReady) != 0;
	decoded.channelLockBits = flags[0] & kScdcChannelLockMask;
	decoded.dscDecodeFail = (flags[0] & kScdcDscDecodeFail) != 0;
	// The two bytes at 0x41-0x42 are the FRL per-lane LTP request nibbles.
	decoded.laneTrainingPattern[0] = flags[1] & 0x0f;
	decoded.laneTrainingPattern[1] = flags[1] >> 4;
	decoded.laneTrainingPattern[2] = flags[2] & 0x0f;
	decoded.laneTrainingPattern[3] = flags[2] >> 4;
	*status = decoded;
	return ScdcStatus::Ok;
}

} // namespace amdgpu_rdna4
