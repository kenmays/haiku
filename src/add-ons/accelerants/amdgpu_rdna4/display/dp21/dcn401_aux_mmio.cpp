#include "dcn401_aux_mmio.h"

#include <string.h>

namespace amdgpu_rdna4 {

namespace {

static const uint32_t kAuxControlEnMask = 0x00000001;
static const uint32_t kAuxControlResetMask = 0x00000010;
static const uint32_t kAuxControlResetDoneMask = 0x00000020;

static const uint32_t kAuxArbStatusMask = 0x0000000c;
static const uint8_t kAuxArbStatusShift = 2;
static const uint32_t kAuxArbSoftwareRequestMask = 0x00010000;
static const uint32_t kAuxArbSoftwareDoneMask = 0x00020000;
static const uint32_t kAuxArbSoftwareOwner = 1;
static const uint32_t kAuxArbDmcuOwner = 2;

static const uint32_t kAuxInterruptDoneAckMask = 0x00000002;

static const uint32_t kAuxSwDataRwMask = 0x00000001;
static const uint32_t kAuxSwDataIndexMask = 0x001f0000;
static const uint8_t kAuxSwDataIndexShift = 16;
static const uint32_t kAuxSwDataAutoIncrementDisableMask = 0x80000000;
static const uint32_t kAuxSwDataMask = 0x0000ff00;
static const uint8_t kAuxSwDataShift = 8;

static const uint32_t kAuxSwControlGoMask = 0x00000001;
static const uint32_t kAuxSwControlStartDelayMask = 0x000000f0;
static const uint8_t kAuxSwControlStartDelayShift = 4;
static const uint32_t kAuxSwControlWriteBytesMask = 0x001f0000;
static const uint8_t kAuxSwControlWriteBytesShift = 16;

static const uint32_t kAuxSwStatusDoneMask = 0x00000001;
static const uint32_t kAuxSwStatusHpdDisconnectMask = 0x00000200;
static const uint32_t kAuxSwStatusTimeoutStateMask = 0x00000070;
static const uint32_t kAuxSwStatusTimeoutMask = 0x00000080;
static const uint32_t kAuxSwStatusInvalidStopMask = 0x00004000;
static const uint32_t kAuxSwStatusNoDetectMask = 0x00100000;
static const uint32_t kAuxSwStatusInvalidHighMask = 0x00400000;
static const uint32_t kAuxSwStatusInvalidLowMask = 0x00800000;
static const uint32_t kAuxSwStatusReplyCountMask = 0x1f000000;
static const uint8_t kAuxSwStatusReplyCountShift = 24;

static uint32_t
SetField(uint32_t original, uint32_t mask, uint8_t shift, uint32_t value)
{
	return (original & ~mask) | ((value << shift) & mask);
}

} // anonymous namespace



Dcn401AuxMmioWindow::Dcn401AuxMmioWindow(volatile uint8_t* mmioBase,
	size_t mmioSize, const uint32_t* dcnRegOffsets, size_t offsetCount,
	Dcn401AuxMmioPlatformOps& platformOps)
	:
	fMmioBase(mmioBase),
	fMmioSize(mmioSize),
	fDcnRegOffsets(dcnRegOffsets),
	fOffsetCount(offsetCount),
	fPlatformOps(platformOps)
{
}


bool
Dcn401AuxMmioWindow::Lock()
{
	return fPlatformOps.Lock();
}


void
Dcn401AuxMmioWindow::Unlock()
{
	fPlatformOps.Unlock();
}


bool
Dcn401AuxMmioWindow::GetByteOffset(uint32_t baseIndex,
	uint32_t registerIndex, size_t* byteOffset) const
{
	if (byteOffset == nullptr || fMmioBase == nullptr
		|| ((uintptr_t)fMmioBase & (sizeof(uint32_t) - 1)) != 0
		|| fDcnRegOffsets == nullptr || baseIndex >= fOffsetCount
		|| fMmioSize < sizeof(uint32_t)) {
		return false;
	}

	const uint64_t registerOffset = (uint64_t)fDcnRegOffsets[baseIndex]
		+ registerIndex;
	const uint64_t offset = registerOffset * sizeof(uint32_t);
	if (offset > fMmioSize - sizeof(uint32_t)
		|| (offset & (sizeof(uint32_t) - 1)) != 0) {
		return false;
	}
	*byteOffset = (size_t)offset;
	return true;
}


bool
Dcn401AuxMmioWindow::Read32(uint32_t baseIndex, uint32_t registerIndex,
	uint32_t* value)
{
	if (value == nullptr)
		return false;
	size_t byteOffset = 0;
	if (!GetByteOffset(baseIndex, registerIndex, &byteOffset))
		return false;

	__sync_synchronize();
	const volatile uint32_t* address
		= (const volatile uint32_t*)(fMmioBase + byteOffset);
	*value = *address;
	__sync_synchronize();
	return true;
}


bool
Dcn401AuxMmioWindow::Write32(uint32_t baseIndex, uint32_t registerIndex,
	uint32_t value)
{
	size_t byteOffset = 0;
	if (!GetByteOffset(baseIndex, registerIndex, &byteOffset))
		return false;

	__sync_synchronize();
	volatile uint32_t* address
		= (volatile uint32_t*)(fMmioBase + byteOffset);
	*address = value;
	__sync_synchronize();
	return true;
}


void
Dcn401AuxMmioWindow::DelayMicroseconds(uint32_t delay)
{
	fPlatformOps.DelayMicroseconds(delay);
}


bool
Dcn401Navi48RegisterOffsets(const uint32_t** offsets, size_t* count)
{
	if (offsets == nullptr || count == nullptr)
		return false;
	// DCN_BASE__INST0_SEG2 from hw_translate_dcn401.c, expressed in
	// dword register indices as required by Dcn401AuxMmioWindow.
	static const uint32_t kRegisterOffsets[3] = {0, 0, 0x34c0};
	*offsets = kRegisterOffsets;
	*count = sizeof(kRegisterOffsets) / sizeof(kRegisterOffsets[0]);
	return true;
}


bool
Dcn401Navi48AuxRegisterMap(uint8_t instance,
	Dcn401AuxRegisterMap* registerMap)
{
	static const uint32_t kAuxControl[4] = {
		0x16b2, 0x16ce, 0x16ea, 0x1706
	};
	static const uint32_t kAuxSwControl[4] = {
		0x16b3, 0x16cf, 0x16eb, 0x1707
	};
	static const uint32_t kAuxArbControl[4] = {
		0x16b4, 0x16d0, 0x16ec, 0x1708
	};
	static const uint32_t kAuxInterruptControl[4] = {
		0x16b5, 0x16d1, 0x16ed, 0x1709
	};
	static const uint32_t kAuxSwStatus[4] = {
		0x16b6, 0x16d2, 0x16ee, 0x170a
	};
	static const uint32_t kAuxSwData[4] = {
		0x16b8, 0x16d4, 0x16f0, 0x170c
	};
	if (registerMap == nullptr || instance >= 4)
		return false;

	Dcn401AuxRegisterMap map = {};
	map.baseIndex = 2;
	map.auxControl = kAuxControl[instance];
	map.auxSwControl = kAuxSwControl[instance];
	map.auxArbControl = kAuxArbControl[instance];
	map.auxInterruptControl = kAuxInterruptControl[instance];
	map.auxSwStatus = kAuxSwStatus[instance];
	map.auxSwData = kAuxSwData[instance];
	map.auxResetMask = kAuxControlResetMask;
	*registerMap = map;
	return true;
}


Dcn401AuxRegisterMap
Dcn401Navi48Aux0RegisterMap()
{
	Dcn401AuxRegisterMap map = {};
	(void)Dcn401Navi48AuxRegisterMap(0, &map);
	return map;
}


Dcn401AuxMmioHardware::Dcn401AuxMmioHardware(Dcn401AuxRegisterIo& io,
	const Dcn401AuxRegisterMap& registerMap, uint32_t pollLimit,
	uint32_t pollDelayUs)
	:
	fIo(io),
	fRegisters(registerMap),
	fPollLimit(pollLimit == 0 ? 1 : pollLimit),
	fPollDelayUs(pollDelayUs),
	fSize(0),
	fActive(false),
	fOwnsEngine(false),
	fLocked(false)
{
}


bool
Dcn401AuxMmioHardware::ReadRegister(uint32_t registerIndex,
	uint32_t* value)
{
	return value != nullptr
		&& fIo.Read32(fRegisters.baseIndex, registerIndex, value);
}


bool
Dcn401AuxMmioHardware::WriteRegister(uint32_t registerIndex,
	uint32_t value)
{
	return fIo.Write32(fRegisters.baseIndex, registerIndex, value);
}


bool
Dcn401AuxMmioHardware::UpdateField(uint32_t registerIndex, uint32_t mask,
	uint8_t shift, uint32_t value)
{
	uint32_t current = 0;
	if (!ReadRegister(registerIndex, &current))
		return false;
	return WriteRegister(registerIndex, SetField(current, mask, shift, value));
}


bool
Dcn401AuxMmioHardware::WaitForField(uint32_t registerIndex, uint32_t mask,
	uint8_t shift, uint32_t expected)
{
	for (uint32_t i = 0; i < fPollLimit; ++i) {
		uint32_t value = 0;
		if (!ReadRegister(registerIndex, &value))
			return false;
		if (((value & mask) >> shift) == expected)
			return true;
		if (fPollDelayUs != 0)
			fIo.DelayMicroseconds(fPollDelayUs);
	}
	return false;
}


bool
Dcn401AuxMmioHardware::AcquireEngine()
{
	uint32_t arb = 0;
	if (!ReadRegister(fRegisters.auxArbControl, &arb))
		return false;
	const uint32_t owner = (arb & kAuxArbStatusMask) >> kAuxArbStatusShift;
	if (owner == kAuxArbDmcuOwner)
		return false;

	uint32_t control = 0;
	if (!ReadRegister(fRegisters.auxControl, &control))
		return false;
	if ((control & kAuxControlEnMask) == 0) {
		control |= kAuxControlEnMask;
		if (fRegisters.auxResetMask != 0)
			control |= kAuxControlResetMask;
		if (!WriteRegister(fRegisters.auxControl, control))
			return false;

		if (fRegisters.auxResetMask != 0) {
			if (!WaitForField(fRegisters.auxControl,
					kAuxControlResetDoneMask, 5, 1)) {
				return false;
			}
			control &= ~kAuxControlResetMask;
			if (!WriteRegister(fRegisters.auxControl, control)
				|| !WaitForField(fRegisters.auxControl,
					kAuxControlResetDoneMask, 5, 0)) {
				return false;
			}
		}
	}

	if (!UpdateField(fRegisters.auxArbControl,
			kAuxArbSoftwareRequestMask, 16, 1)) {
		return false;
	}
	if (!ReadRegister(fRegisters.auxArbControl, &arb)) {
		(void)UpdateField(fRegisters.auxArbControl,
			kAuxArbSoftwareRequestMask, 16, 0);
		return false;
	}
	if (((arb & kAuxArbStatusMask) >> kAuxArbStatusShift)
		!= kAuxArbSoftwareOwner) {
		(void)UpdateField(fRegisters.auxArbControl,
			kAuxArbSoftwareRequestMask, 16, 0);
		return false;
	}
	fOwnsEngine = true;
	return true;
}


void
Dcn401AuxMmioHardware::ReleaseEngine()
{
	if (fOwnsEngine) {
		uint32_t arb = 0;
		if (ReadRegister(fRegisters.auxArbControl, &arb)) {
			// Match the reused DCE110 engine: signal that software is
			// done using AUX. Hardware updates the ownership status; do not
			// clear the request bit as part of the release write.
			arb = SetField(arb, kAuxArbSoftwareDoneMask, 17, 1);
			(void)WriteRegister(fRegisters.auxArbControl, arb);
		}
		fOwnsEngine = false;
	}
	if (fLocked) {
		fIo.Unlock();
		fLocked = false;
	}
}


void
Dcn401AuxMmioHardware::ResetEngine()
{
	uint32_t control = 0;
	if (!ReadRegister(fRegisters.auxControl, &control))
		return;
	control |= kAuxControlEnMask | kAuxControlResetMask;
	if (!WriteRegister(fRegisters.auxControl, control))
		return;
	(void)WaitForField(fRegisters.auxControl, kAuxControlResetDoneMask, 5, 1);
	control &= ~kAuxControlResetMask;
	(void)WriteRegister(fRegisters.auxControl, control);
	(void)WaitForField(fRegisters.auxControl, kAuxControlResetDoneMask, 5, 0);
}


Dcn401AuxIoStatus
Dcn401AuxMmioHardware::Submit(uint8_t request, uint32_t address,
	const uint8_t* txData, uint8_t size)
{
	const bool isWrite = request == kDpAuxNativeWrite
		|| (request & 0x03) == kDpAuxI2cWrite;
	const bool validRequest = request == kDpAuxNativeRead
		|| request == kDpAuxNativeWrite
		|| request == kDpAuxI2cRead
		|| request == (kDpAuxI2cRead | kDpAuxI2cMot)
		|| request == kDpAuxI2cWrite
		|| request == (kDpAuxI2cWrite | kDpAuxI2cMot)
		|| request == kDpAuxI2cWriteStatusUpdate
		|| request == (kDpAuxI2cWriteStatusUpdate | kDpAuxI2cMot);
	if (fActive)
		return Dcn401AuxIoStatus::Busy;
	if (!validRequest || address > 0xfffff || size > kDpAuxMaxPayload
		|| (isWrite && size != 0 && txData == nullptr)) {
		return Dcn401AuxIoStatus::Error;
	}
	if (fLocked || !fIo.Lock())
		return Dcn401AuxIoStatus::Busy;
	fLocked = true;

	if (!AcquireEngine()) {
		ReleaseEngine();
		return Dcn401AuxIoStatus::Busy;
	}

	if (!UpdateField(fRegisters.auxInterruptControl,
			kAuxInterruptDoneAckMask, 1, 1)
		|| !WaitForField(fRegisters.auxSwStatus,
			kAuxSwStatusDoneMask, 0, 0)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}

	const uint32_t writeBytes = size == 0 ? 3
		: (uint32_t)4 + (isWrite ? size : 0);
	uint32_t control = 0;
	if (!ReadRegister(fRegisters.auxSwControl, &control)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}
	control = SetField(control, kAuxSwControlStartDelayMask,
		kAuxSwControlStartDelayShift, 0);
	control = SetField(control, kAuxSwControlWriteBytesMask,
		kAuxSwControlWriteBytesShift, writeBytes);
	if (!WriteRegister(fRegisters.auxSwControl, control)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}

	uint32_t fifo = 0;
	if (!ReadRegister(fRegisters.auxSwData, &fifo)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}
	fifo = SetField(fifo, kAuxSwDataIndexMask, kAuxSwDataIndexShift, 0);
	fifo = SetField(fifo, kAuxSwDataRwMask, 0, 0);
	fifo = SetField(fifo, kAuxSwDataAutoIncrementDisableMask, 31, 1);
	const uint32_t header = request | ((address & 0xf0000) >> 16);
	fifo = SetField(fifo, kAuxSwDataMask, kAuxSwDataShift, header);
	if (!WriteRegister(fRegisters.auxSwData, fifo)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}

	fifo = SetField(fifo, kAuxSwDataAutoIncrementDisableMask, 31, 0);
	fifo = SetField(fifo, kAuxSwDataMask, kAuxSwDataShift,
		(address >> 8) & 0xff);
	if (!WriteRegister(fRegisters.auxSwData, fifo)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}
	fifo = SetField(fifo, kAuxSwDataMask, kAuxSwDataShift, address & 0xff);
	if (!WriteRegister(fRegisters.auxSwData, fifo)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}

	if (size != 0) {
		fifo = SetField(fifo, kAuxSwDataMask, kAuxSwDataShift, size - 1);
		if (!WriteRegister(fRegisters.auxSwData, fifo)) {
			ReleaseEngine();
			return Dcn401AuxIoStatus::Error;
		}
	}
	if (isWrite) {
		for (uint8_t i = 0; i < size; ++i) {
			fifo = SetField(fifo, kAuxSwDataMask, kAuxSwDataShift,
				txData[i]);
			if (!WriteRegister(fRegisters.auxSwData, fifo)) {
				ReleaseEngine();
				return Dcn401AuxIoStatus::Error;
			}
		}
	}

	if (!UpdateField(fRegisters.auxSwControl, kAuxSwControlGoMask, 0, 1)) {
		AbortAndReset();
		return Dcn401AuxIoStatus::Error;
	}

	fSize = size;
	fActive = true;
	return Dcn401AuxIoStatus::Ok;
}


Dcn401AuxPollStatus
Dcn401AuxMmioHardware::Poll(Dcn401AuxResult& result)
{
	if (!fActive)
		return Dcn401AuxPollStatus::Error;

	uint32_t status = 0;
	if (!ReadRegister(fRegisters.auxSwStatus, &status)) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}
	if ((status & kAuxSwStatusDoneMask) == 0)
		return Dcn401AuxPollStatus::Pending;

	const uint32_t errorMask = kAuxSwStatusHpdDisconnectMask
		| kAuxSwStatusTimeoutStateMask | kAuxSwStatusTimeoutMask
		| kAuxSwStatusInvalidStopMask | kAuxSwStatusNoDetectMask
		| kAuxSwStatusInvalidHighMask | kAuxSwStatusInvalidLowMask;
	const uint32_t replyCount = (status & kAuxSwStatusReplyCountMask)
		>> kAuxSwStatusReplyCountShift;
	if ((status & errorMask) != 0 || replyCount == 0) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}

	uint32_t fifo = 0;
	if (!ReadRegister(fRegisters.auxSwData, &fifo)) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}
	fifo = SetField(fifo, kAuxSwDataIndexMask, kAuxSwDataIndexShift, 0);
	fifo = SetField(fifo, kAuxSwDataAutoIncrementDisableMask, 31, 1);
	fifo = SetField(fifo, kAuxSwDataRwMask, 0, 1);
	if (!WriteRegister(fRegisters.auxSwData, fifo)) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}

	uint32_t data = 0;
	if (!ReadRegister(fRegisters.auxSwData, &data)) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}
	const uint8_t replyCode = (uint8_t)(((data & kAuxSwDataMask)
		>> kAuxSwDataShift) >> 4);
	const uint32_t payloadBytes = replyCount - 1;
	if (replyCode == 0 && payloadBytes > fSize) {
		fActive = false;
		return Dcn401AuxPollStatus::Error;
	}

	result.reply = replyCode;
	result.transferred = 0;
	memset(result.data, 0, sizeof(result.data));
	if (replyCode == 0) {
		for (uint32_t i = 0; i < payloadBytes; ++i) {
			if (!ReadRegister(fRegisters.auxSwData, &data)) {
				fActive = false;
				return Dcn401AuxPollStatus::Error;
			}
			result.data[i] = (uint8_t)((data & kAuxSwDataMask)
				>> kAuxSwDataShift);
		}
		result.transferred = (uint8_t)payloadBytes;
	}

	fActive = false;
	ReleaseEngine();
	return Dcn401AuxPollStatus::Complete;
}


void
Dcn401AuxMmioHardware::AbortAndReset()
{
	fActive = false;
	if (fLocked && fOwnsEngine)
		ResetEngine();
	ReleaseEngine();
}


void
Dcn401AuxMmioHardware::DelayMicroseconds(uint32_t delay)
{
	fIo.DelayMicroseconds(delay);
}

} // namespace amdgpu_rdna4
