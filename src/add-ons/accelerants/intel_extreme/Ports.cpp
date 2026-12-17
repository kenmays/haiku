/*
 * Copyright 2006-2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Michael Lotz, mmlr@mlotz.ch
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 *		Rudolf Cornelissen, ruud@highsand-juicylake.nl
 */


#include "Ports.h"

#include <ddc.h>
#include <dp_raw.h>
#include <stdlib.h>
#include <string.h>
#include <Debug.h>
#include <KernelExport.h>

#include "accelerant.h"
#include "accelerant_protos.h"
#include "intel_extreme.h"
#include "haswell_ddi_validation.h"

#include "FlexibleDisplayInterface.h"
#include "PanelFitter.h"
#include "TigerLakePLL.h"

#include <new>


#undef TRACE
#define TRACE_PORTS
#ifdef TRACE_PORTS
#   define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#   define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


static status_t
configure_fdi_link(Pipe* pipe, const display_timing& timing)
{
	display_timing linkTiming = timing;
	FDILink* link = pipe->FDI();
	if (link == NULL)
		return B_OK;

	uint32 lanes = 0;
	uint32 linkBandwidth = 0;
	uint32 bitsPerPixel = 0;
	status_t status = link->PreTrain(&linkTiming, &linkBandwidth,
		&lanes, &bitsPerPixel);
	if (status != B_OK)
		return status;

	status = pipe->SetFDILink(linkTiming, linkBandwidth, lanes, bitsPerPixel);
	if (status != B_OK)
		return status;

	return link->Train(&linkTiming, lanes);
}


static bool
wait_for_set(addr_t address, uint32 mask, uint32 timeout)
{
	int interval = 50;
	uint32 i = 0;
	for(i = 0; i <= timeout; i += interval) {
		spin(interval);
		if ((read32(address) & mask) != 0)
			return true;
	}
	return false;
}


static bool
wait_for_clear(addr_t address, uint32 mask, uint32 timeout)
{
	int interval = 50;
	uint32 i = 0;
	for(i = 0; i <= timeout; i += interval) {
		spin(interval);
		if ((read32(address) & mask) == 0)
			return true;
	}
	return false;
}


static uint32
wait_for_clear_status(addr_t address, uint32 mask, uint32 timeout)
{
	int interval = 50;
	uint32 i = 0;
	uint32 status = 0;
	for(i = 0; i <= timeout; i += interval) {
		spin(interval);
		status = read32(address);
		if ((status & mask) == 0)
			return status;
	}
	return status;
}


Port::Port(port_index index, const char* baseName)
	:
	fPipe(NULL),
	fEDIDState(B_NO_INIT),
	fPortIndex(index),
	fPortName(NULL)
{
	char portID[2];
	portID[0] = 'A' + index - INTEL_PORT_A;
	portID[1] = 0;

	char buffer[32];
	buffer[0] = 0;

	strlcat(buffer, baseName, sizeof(buffer));
	strlcat(buffer, " ", sizeof(buffer));
	strlcat(buffer, portID, sizeof(buffer));
	fPortName = strdup(buffer);
}


Port::~Port()
{
	free(fPortName);
}


bool
Port::HasEDID()
{
	if (fEDIDState == B_NO_INIT)
		GetEDID(NULL);

	return fEDIDState == B_OK;
}


status_t
Port::SetPipe(Pipe* pipe)
{
	CALLED();

	if (pipe == NULL) {
		ERROR("%s: Invalid pipe provided!\n", __func__);
		return B_ERROR;
	}

	uint32 portRegister = _PortRegister();
	if (portRegister == 0) {
		ERROR("%s: Invalid PortRegister ((0x%" B_PRIx32 ") for %s\n", __func__,
			portRegister, PortName());
		return B_ERROR;
	}

	// TODO: UnAssignPipe?  This likely needs reworked a little
	if (fPipe != NULL) {
		ERROR("%s: Can't reassign display pipe (yet)\n", __func__);
		return B_ERROR;
	}

	switch (pipe->Index()) {
		case INTEL_PIPE_B:
			TRACE("%s: Assigning %s (0x%" B_PRIx32 ") to pipe B\n", __func__,
				PortName(), portRegister);
			break;
		case INTEL_PIPE_C:
			TRACE("%s: Assigning %s (0x%" B_PRIx32 ") to pipe C\n", __func__,
				PortName(), portRegister);
			break;
		case INTEL_PIPE_D:
			TRACE("%s: Assigning %s (0x%" B_PRIx32 ") to pipe D\n", __func__,
				PortName(), portRegister);
			break;
		default:
			TRACE("%s: Assigning %s (0x%" B_PRIx32 ") to pipe A\n", __func__,
				PortName(), portRegister);
			break;
	}

	uint32 portState = read32(portRegister);

	// generation 6 gfx SandyBridge/SNB non-DP use the same 2 bits on all ports (eDP = 1 bit).
	// generation 7 gfx IvyBridge/IVB non-DP use the same 2 bits on all ports (eDP = 2 bits).
	// DP ports/all DDI ports: Pipe selections works differently, via own SetPipe() implementation.
	if (gInfo->shared_info->pch_info == INTEL_PCH_CPT) {
		portState &= ~PORT_TRANS_SEL_MASK;
		switch (pipe->Index()) {
			case INTEL_PIPE_B:
				write32(portRegister, portState | PORT_TRANS_B_SEL_CPT);
				break;
			case INTEL_PIPE_C:
				write32(portRegister, portState | PORT_TRANS_C_SEL_CPT);
				break;
			default:
				write32(portRegister, portState | PORT_TRANS_A_SEL_CPT);
				break;
		}
	} else {
		// generation 3/4/5 gfx uses the same single bit on all ports
		if (pipe->Index() == INTEL_PIPE_A)
			write32(portRegister, portState & ~DISPLAY_MONITOR_PIPE_B);
		else
			write32(portRegister, portState | DISPLAY_MONITOR_PIPE_B);
	}
	fPipe = pipe;

	if (fPipe == NULL)
		return B_NO_MEMORY;

	// Disable display pipe until modesetting enables it
	if (fPipe->IsEnabled())
		fPipe->Enable(false);

	read32(portRegister);

	return B_OK;
}


status_t
Port::Power(bool enabled)
{
	if (fPipe == NULL) {
		ERROR("%s: Setting power mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	fPipe->Enable(enabled);

	return B_OK;
}


status_t
Port::GetEDID(edid1_info* edid, bool forceRead)
{
	CALLED();

	if (fEDIDState == B_NO_INIT || forceRead) {
		TRACE("%s: trying to read EDID\n", PortName());

		i2c_bus bus;
		fEDIDState = SetupI2c(&bus);
		if (fEDIDState == B_OK)
			fEDIDState = ddc2_read_edid1(&bus, &fEDIDInfo, NULL, NULL);

		// Some hybrid HDMI/DP ports expose AUX first and a GPIO DDC
		// fallback. Try the fallback after either setup or transfer failure.
		if (fEDIDState != B_OK && SetupI2cFallback(&bus) == B_OK)
			fEDIDState = ddc2_read_edid1(&bus, &fEDIDInfo, NULL, NULL);

		if (fEDIDState == B_OK) {
			TRACE("%s: found EDID/E-EDID information!\n", PortName());
			edid_dump(&fEDIDInfo);
		}
	}

	if (fEDIDState != B_OK) {
		TRACE("%s: no EDID information found.\n", PortName());
		return fEDIDState;
	}

	if (edid != NULL)
		memcpy(edid, &fEDIDInfo, sizeof(edid1_info));

	return B_OK;
}


status_t
Port::SetupI2c(i2c_bus *bus)
{
	addr_t ddcRegister = _DDCRegister();
	if (ddcRegister == 0) {
		TRACE("%s: no DDC register found\n", PortName());
		fEDIDState = B_ERROR;
		return fEDIDState;
	}

	TRACE("%s: using ddc @ 0x%" B_PRIxADDR "\n", PortName(), ddcRegister);

	ddc2_init_timing(bus);
	bus->cookie = (void*)ddcRegister;
	bus->set_signals = &_SetI2CSignals;
	bus->get_signals = &_GetI2CSignals;

	return B_OK;
}


status_t
Port::SetupI2cFallback(i2c_bus *bus)
{
	return B_ERROR;
}


status_t
Port::GetPLLLimits(pll_limits& limits)
{
	return B_ERROR;
}

 
status_t
Port::ValidateDisplayMode(const display_mode& mode) const
{
	const display_timing& timing = mode.timing;
	if (timing.pixel_clock == 0 || timing.h_display == 0
		|| timing.v_display == 0 || timing.h_total == 0
		|| timing.v_total == 0 || timing.h_sync_start < timing.h_display
		|| timing.h_sync_end <= timing.h_sync_start
		|| timing.h_total <= timing.h_sync_end
		|| timing.v_sync_start < timing.v_display
		|| timing.v_sync_end <= timing.v_sync_start
		|| timing.v_total <= timing.v_sync_end)
		return B_BAD_VALUE;

	if (gInfo->shared_info->device_type.Generation() <= 6
		&& (timing.h_display > 4096 || timing.v_display > 4096
			|| timing.h_total > 8192 || timing.v_total > 8192))
		return B_BAD_VALUE;

	// Use only cached EDID data: preflight must not start DDC/AUX traffic.
	if (fEDIDState != B_OK)
		return B_OK;

	for (uint32 i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; i++) {
		const edid1_detailed_monitor& descriptor = fEDIDInfo.detailed_monitor[i];
		if (descriptor.monitor_desc_type != EDID1_MONITOR_RANGES)
			continue;

		const edid1_monitor_range& range = descriptor.data.monitor_range;
		if (range.max_clock != 0
			&& timing.pixel_clock > (uint32)range.max_clock * 10000)
			return B_BAD_VALUE;

		uint64 horizontalNumerator = timing.pixel_clock;
		uint64 horizontalDenominator = timing.h_total;
		if ((range.min_h != 0
				&& horizontalNumerator < (uint64)range.min_h * horizontalDenominator)
			|| (range.max_h != 0
				&& horizontalNumerator > (uint64)range.max_h * horizontalDenominator))
			return B_BAD_VALUE;

		uint64 verticalNumerator = (uint64)timing.pixel_clock * 1000;
		if ((timing.flags & B_TIMING_INTERLACED) != 0)
			verticalNumerator *= 2;
		uint64 verticalDenominator = (uint64)timing.h_total * timing.v_total;
		if ((range.min_v != 0
				&& verticalNumerator < (uint64)range.min_v * verticalDenominator)
			|| (range.max_v != 0
				&& verticalNumerator > (uint64)range.max_v * verticalDenominator))
			return B_BAD_VALUE;
	}

	return B_OK;
}


pipe_index
Port::PipePreference()
{
	CALLED();
	// Ideally we could just return INTEL_PIPE_ANY for all devices by default, but
	// this doesn't quite work yet. We need to use the BIOS presetup pipes for now.
	if (gInfo->shared_info->device_type.Generation() < 4)
		return INTEL_PIPE_ANY;

	// Notes:
	// - The BIOSes seen sofar do not use PIPE C by default.
	// - The BIOSes seen sofar program transcoder A to PIPE A, etc.
	// - Later devices add a pipe C alongside the added transcoder C.

	if ((gInfo->shared_info->device_type.Generation() <= 7) &&
		(!gInfo->shared_info->device_type.HasDDI())) {
		uint32 portState = read32(_PortRegister());
		if (gInfo->shared_info->pch_info == INTEL_PCH_CPT) {
			portState &= PORT_TRANS_SEL_MASK;
			if (portState == PORT_TRANS_B_SEL_CPT)
				return INTEL_PIPE_B;
			else
				return INTEL_PIPE_A;
		} else {
			if (portState & DISPLAY_MONITOR_PIPE_B)
				return INTEL_PIPE_B;
			else
				return INTEL_PIPE_A;
		}
	}

	if (gInfo->shared_info->device_type.HasDDI()) {
		// Haswell's eDP transcoder is shared by pipes A/B/C. Its input
		// selection is not the DDI port-select field used by A/B/C.
		if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
			&& PortIndex() == INTEL_PORT_A) {
			uint32 edpState = read32(PIPE_DDI_FUNC_CTL_EDP);
			if ((edpState & PIPE_DDI_FUNC_CTL_ENABLE) != 0) {
				switch (edpState & PIPE_DDI_EDP_INPUT_MASK) {
					case PIPE_DDI_EDP_INPUT_A_ON:
					case PIPE_DDI_EDP_INPUT_A_ONOFF:
						return INTEL_PIPE_A;
					case PIPE_DDI_EDP_INPUT_B_ONOFF:
						return INTEL_PIPE_B;
					case PIPE_DDI_EDP_INPUT_C_ONOFF:
						return INTEL_PIPE_C;
					default:
						ERROR("%s: Unknown Haswell eDP input selection 0x%" B_PRIx32 "\n",
							__func__, edpState & PIPE_DDI_EDP_INPUT_MASK);
						return INTEL_PIPE_ANY;
				}
			}
		}

		// EDP ignores the normal DDI port-select field, so never inspect
		// its function-control register while finding a B/C/D/E route.
		uint32 pipeState = 0;
		uint32 pipeLimit = gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
			? 3 : 4;
		for (uint32 pipeCnt = 0; pipeCnt < pipeLimit; pipeCnt++) {
			switch (pipeCnt) {
				case 0:
					pipeState = read32(PIPE_DDI_FUNC_CTL_A);
					break;
				case 1:
					pipeState = read32(PIPE_DDI_FUNC_CTL_B);
					break;
				case 2:
					pipeState = read32(PIPE_DDI_FUNC_CTL_C);
					break;
				default:
					pipeState = read32(PIPE_DDI_FUNC_CTL_EDP);
					break;
			}

			if ((((pipeState & PIPE_DDI_SELECT_MASK) >> PIPE_DDI_SELECT_SHIFT) + 1)
				== (uint32)PortIndex()) {
				switch (pipeCnt) {
					case 0:
						return INTEL_PIPE_A;
					case 1:
						return INTEL_PIPE_B;
					case 2:
						return INTEL_PIPE_C;
					default:
						return INTEL_PIPE_D;
				}
			}
		}
	}

	return INTEL_PIPE_ANY;
}


status_t
Port::_GetI2CSignals(void* cookie, int* _clock, int* _data)
{
	addr_t ioRegister = (addr_t)cookie;
	uint32 value = read32(ioRegister);

	*_clock = (value & I2C_CLOCK_VALUE_IN) != 0;
	*_data = (value & I2C_DATA_VALUE_IN) != 0;

	return B_OK;
}


status_t
Port::_SetI2CSignals(void* cookie, int clock, int data)
{
	addr_t ioRegister = (addr_t)cookie;
	uint32 value;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_83x)) {
		// on these chips, the reserved values are fixed
		value = 0;
	} else {
		// on all others, we have to preserve them manually
		value = read32(ioRegister) & I2C_RESERVED;
	}

	// if we send clk or data, we always send low logic level;
	// if we want to send high level, we actually receive and let the
	// external pullup resistors create the high level on the bus.
	value |= I2C_DATA_VALUE_MASK;  //sets data = 0, always latch
	value |= I2C_CLOCK_VALUE_MASK; //sets clock = 0, always latch

	if (data != 0)
		value |= I2C_DATA_DIRECTION_MASK;
	else {
		value |= I2C_DATA_DIRECTION_MASK | I2C_DATA_DIRECTION_OUT;
	}

	if (clock != 0)
		value |= I2C_CLOCK_DIRECTION_MASK;
	else {
		value |= I2C_CLOCK_DIRECTION_MASK | I2C_CLOCK_DIRECTION_OUT;
	}

	write32(ioRegister, value);
	read32(ioRegister);
		// make sure the PCI bus has flushed the write

	return B_OK;
}


bool
Port::_IsPortInVBT(uint32* foundIndex)
{
	// check VBT mapping
	bool found = false;
	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	for (uint32 i = 0; i < deviceConfigCount; i++) {
		child_device_config& config = gInfo->shared_info->device_configs[i];
		if (config.dvo_port > DVO_PORT_HDMII) {
			ERROR("%s: DVO port unknown\n", __func__);
			continue;
		}
		dvo_port port = (dvo_port)config.dvo_port;
		switch (PortIndex()) {
			case INTEL_PORT_A:
				found = port == DVO_PORT_HDMIA || port == DVO_PORT_DPA;
				break;
			case INTEL_PORT_B:
				found = port == DVO_PORT_HDMIB || port == DVO_PORT_DPB;
				break;
			case INTEL_PORT_C:
				found = port == DVO_PORT_HDMIC || port == DVO_PORT_DPC;
				break;
			case INTEL_PORT_D:
				found = port == DVO_PORT_HDMID || port == DVO_PORT_DPD;
				break;
			case INTEL_PORT_E:
				found = port == DVO_PORT_HDMIE || port == DVO_PORT_DPE || port == DVO_PORT_CRT;
				break;
			case INTEL_PORT_F:
				found = port == DVO_PORT_HDMIF || port == DVO_PORT_DPF;
				break;
			case INTEL_PORT_G:
				found = port == DVO_PORT_HDMIG || port == DVO_PORT_DPG;
				break;
			default:
				ERROR("%s: DDI port unknown\n", __func__);
				break;
		}
		if (found) {
			if (foundIndex != NULL)
				*foundIndex = i;
			break;
		}
	}
	return found;
}


bool
Port::_IsDisplayPortInVBT()
{
	uint32 foundIndex = 0;
	if (!_IsPortInVBT(&foundIndex))
		return false;
	child_device_config& config = gInfo->shared_info->device_configs[foundIndex];
	return config.aux_channel > 0 && (config.device_type & DEVICE_TYPE_DISPLAYPORT_OUTPUT) != 0;
}


bool
Port::_IsHdmiInVBT()
{
	uint32 foundIndex = 0;
	if (!_IsPortInVBT(&foundIndex))
		return false;
	child_device_config& config = gInfo->shared_info->device_configs[foundIndex];
	return config.ddc_pin > 0 && ((config.device_type & DEVICE_TYPE_NOT_HDMI_OUTPUT) == 0
			|| (config.device_type & DEVICE_TYPE_TMDS_DVI_SIGNALING) != 0);
}


bool
Port::_IsEDPPort()
{
	uint32 foundIndex = 0;
	if (!_IsPortInVBT(&foundIndex))
		return false;
	child_device_config& config = gInfo->shared_info->device_configs[foundIndex];
	return (config.device_type & (DEVICE_TYPE_INTERNAL_CONNECTOR | DEVICE_TYPE_DISPLAYPORT_OUTPUT))
		== (DEVICE_TYPE_INTERNAL_CONNECTOR | DEVICE_TYPE_DISPLAYPORT_OUTPUT);
}


addr_t
Port::_DDCPin()
{
	uint32 foundIndex = 0;
	if (!_IsPortInVBT(&foundIndex))
		return 0;
	child_device_config& config = gInfo->shared_info->device_configs[foundIndex];
	if (gInfo->shared_info->pch_info >= INTEL_PCH_ICP) {
		switch (config.ddc_pin) {
			case 1:
				return INTEL_I2C_IO_A;
			case 2:
				return INTEL_I2C_IO_B;
			case 3:
				return INTEL_I2C_IO_C;
			case 4:
				return INTEL_I2C_IO_I;
			case 5:
				return INTEL_I2C_IO_J;
			case 6:
				return INTEL_I2C_IO_K;
			case 7:
				return INTEL_I2C_IO_L;
			case 8:
				return INTEL_I2C_IO_M;
			case 9:
				return INTEL_I2C_IO_N;
			default:
				return 0;
		}
	} else if (gInfo->shared_info->pch_info >= INTEL_PCH_CNP) {
		switch (config.ddc_pin) {
			case 1:
				return INTEL_I2C_IO_A;
			case 2:
				return INTEL_I2C_IO_B;
			case 3:
				return INTEL_I2C_IO_D;
			case 4:
				return INTEL_I2C_IO_C;
			default:
				return 0;
		}
	} else if (gInfo->shared_info->device_type.Generation() == 9) {
		switch (config.ddc_pin) {
			case 4:
				return INTEL_I2C_IO_D;
			case 5:
				return INTEL_I2C_IO_E;
			case 6:
				return INTEL_I2C_IO_F;
			default:
				return 0;
		}
	} else if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_BDW)) {
		switch (config.ddc_pin) {
			case 2:
				return INTEL_I2C_IO_A;
			case 4:
				return INTEL_I2C_IO_D;
			case 5:
				return INTEL_I2C_IO_E;
			case 6:
				return INTEL_I2C_IO_F;
			default:
				return 0;
		}
	} else {
		switch (config.ddc_pin) {
			case 1:
				return INTEL_I2C_IO_B;
			case 2:
				return INTEL_I2C_IO_A;
			case 3:
				return INTEL_I2C_IO_C;
			case 4:
				return INTEL_I2C_IO_D;
			case 5:
				return INTEL_I2C_IO_E;
			case 6:
				return INTEL_I2C_IO_F;
			default:
				return 0;
		}
	}

}


status_t
Port::_SetupDpAuxI2c(i2c_bus *bus)
{
	CALLED();

	ddc2_init_timing(bus);
	bus->cookie = this;
	bus->send_receive = &_DpAuxSendReceiveHook;

	if (gInfo->shared_info->device_type.Generation() >= 11) {
		uint32 value = read32(ICL_PWR_WELL_CTL_AUX2);
		if ((value & HSW_PWR_WELL_CTL_STATE(0)) != 0)
			return B_OK;

		write32(ICL_PWR_WELL_CTL_AUX2, value | HSW_PWR_WELL_CTL_REQ(0));
		if (!wait_for_set(ICL_PWR_WELL_CTL_AUX2, HSW_PWR_WELL_CTL_STATE(0), 1000))
			ERROR("%s: %s AUX didn't power on within 1000us!\n", __func__, PortName());
	}
	return B_OK;
}


status_t
Port::_DpAuxSendReceive(uint32 slaveAddress,
	const uint8 *writeBuffer, size_t writeLength, uint8 *readBuffer, size_t readLength)
{
	if (slaveAddress > 0x7f || (writeLength > 0 && writeBuffer == NULL)
		|| (readLength > 0 && readBuffer == NULL)) {
		return B_BAD_VALUE;
	}

	size_t transferLength = 16;

	dp_aux_msg message;
	memset(&message, 0, sizeof(message));

	if (writeBuffer != NULL) {
		message.address = slaveAddress;
		message.buffer = NULL;
		message.request = DP_AUX_I2C_WRITE;
		if (writeLength > 0 || readLength > 0)
			message.request |= DP_AUX_I2C_MOT;
		message.size = 0;

		bool acknowledged = false;
		for (int attempt = 0; attempt < 7; attempt++) {
			ssize_t result = _DpAuxTransfer(&message);
			if (result < 0)
				return result;

			switch (message.reply & DP_AUX_I2C_REPLY_MASK) {
				case DP_AUX_I2C_REPLY_ACK:
					acknowledged = true;
					break;
				case DP_AUX_I2C_REPLY_NACK:
					return B_IO_ERROR;
				case DP_AUX_I2C_REPLY_DEFER:
					snooze(400);
					continue;
				default:
					return B_ERROR;
			}
			break;
		}
		if (!acknowledged)
			return B_BUSY;

		for (size_t i = 0; i < writeLength;) {
			message.buffer = (void*)(writeBuffer + i);
			message.size = min_c(transferLength, writeLength - i);
			// Preserve the I2C transaction across a following read phase.
			if (writeLength - i > transferLength || readLength > 0)
				message.request |= DP_AUX_I2C_MOT;
			else
				message.request &= ~DP_AUX_I2C_MOT;

			acknowledged = false;
			ssize_t transferred = 0;
			for (int attempt = 0; attempt < 7; attempt++) {
				transferred = _DpAuxTransfer(&message);
				if (transferred < 0)
					return transferred;

				switch (message.reply & DP_AUX_I2C_REPLY_MASK) {
					case DP_AUX_I2C_REPLY_ACK:
						acknowledged = true;
						break;
					case DP_AUX_I2C_REPLY_NACK:
						return B_IO_ERROR;
					case DP_AUX_I2C_REPLY_DEFER:
						snooze(400);
						continue;
					default:
						return B_ERROR;
				}
				break;
			}
			if (!acknowledged)
				return B_BUSY;
			if (transferred <= 0 || transferred > message.size)
				return B_IO_ERROR;
			i += transferred;
		}
	}

	if (readBuffer != NULL) {
		message.address = slaveAddress;
		message.buffer = NULL;
		message.request = DP_AUX_I2C_READ | DP_AUX_I2C_MOT;
		message.size = 0;

		bool acknowledged = false;
		for (int attempt = 0; attempt < 7; attempt++) {
			ssize_t result = _DpAuxTransfer(&message);
			if (result < 0)
				return result;

			switch (message.reply & DP_AUX_I2C_REPLY_MASK) {
				case DP_AUX_I2C_REPLY_ACK:
					acknowledged = true;
					break;
				case DP_AUX_I2C_REPLY_NACK:
					return B_IO_ERROR;
				case DP_AUX_I2C_REPLY_DEFER:
					snooze(400);
					continue;
				default:
					return B_ERROR;
			}
			break;
		}
		if (!acknowledged)
			return B_BUSY;

		for (size_t i = 0; i < readLength;) {
			message.buffer = readBuffer + i;
			message.size = min_c(transferLength, readLength - i);
			if (readLength - i > transferLength)
				message.request |= DP_AUX_I2C_MOT;
			else
				message.request &= ~DP_AUX_I2C_MOT;

			acknowledged = false;
			ssize_t transferred = 0;
			for (int attempt = 0; attempt < 7; attempt++) {
				transferred = _DpAuxTransfer(&message);
				if (transferred < 0)
					return transferred;

				switch (message.reply & DP_AUX_I2C_REPLY_MASK) {
					case DP_AUX_I2C_REPLY_ACK:
						acknowledged = true;
						break;
					case DP_AUX_I2C_REPLY_NACK:
						return B_IO_ERROR;
					case DP_AUX_I2C_REPLY_DEFER:
						snooze(400);
						continue;
					default:
						return B_ERROR;
				}
				break;
			}
			if (!acknowledged)
				return B_BUSY;
			if (transferred <= 0 || transferred > message.size)
				return B_IO_ERROR;
			i += transferred;
		}
	}

	return B_OK;
}


status_t
Port::_DpAuxSendReceiveHook(const struct i2c_bus *bus, uint32 slaveAddress,
	const uint8 *writeBuffer, size_t writeLength, uint8 *readBuffer, size_t readLength)
{
	CALLED();
	Port* port = (Port*)bus->cookie;
	return port->_DpAuxSendReceive(slaveAddress, writeBuffer, writeLength, readBuffer, readLength);
}


ssize_t
Port::_DpAuxTransfer(dp_aux_msg* message)
{
	CALLED();
	if (message == NULL) {
		ERROR("%s: DP message is invalid!\n", __func__);
		return B_ERROR;
	}

	if (message->size > 16) {
		ERROR("%s: Too many bytes! (%" B_PRIuSIZE ")\n", __func__,
			message->size);
		return B_ERROR;
	}

	uint8 transmitSize = message->size > 0 ? 4 : 3;
	uint8 receiveSize;

	switch(message->request & ~DP_AUX_I2C_MOT) {
		case DP_AUX_NATIVE_WRITE:
		case DP_AUX_I2C_WRITE:
		case DP_AUX_I2C_WRITE_STATUS_UPDATE:
			transmitSize += message->size;
			break;
	}

	// If not bare address, check for buffer
	if (message->size > 0 && message->buffer == NULL) {
		ERROR("%s: DP message uninitalized buffer!\n", __func__);
		return B_ERROR;
	}

	uint8 receiveBuffer[20];
	uint8 transmitBuffer[20];
	transmitBuffer[0] = (message->request << 4) | ((message->address >> 16) & 0xf);
	transmitBuffer[1] = (message->address >> 8) & 0xff;
	transmitBuffer[2] = message->address & 0xff;
	transmitBuffer[3] = message->size != 0 ? (message->size - 1) : 0;

	uint8 retry;
	for (retry = 0; retry < 7; retry++) {
		ssize_t result = B_ERROR;
		switch(message->request & ~DP_AUX_I2C_MOT) {
			case DP_AUX_NATIVE_WRITE:
			case DP_AUX_I2C_WRITE:
			case DP_AUX_I2C_WRITE_STATUS_UPDATE:
				// AUX write replies contain only the reply code byte. The
				// byte-count field is present on read replies, not writes.
				receiveSize = 1;
				if (message->buffer != NULL)
					memcpy(transmitBuffer + 4, message->buffer, message->size);
				result = _DpAuxTransfer(transmitBuffer,
					transmitSize, receiveBuffer, receiveSize);
				if (result > 0) {
					message->reply = receiveBuffer[0] >> 4;
					result = message->size;
				}
				break;
			case DP_AUX_NATIVE_READ:
			case DP_AUX_I2C_READ:
				receiveSize = message->size + 1;
				result = _DpAuxTransfer(transmitBuffer,
					transmitSize, receiveBuffer, receiveSize);
				if (result > 0) {
					message->reply = receiveBuffer[0] >> 4;
					result--;
					// Native DPCD reads are fixed-length register transfers.
					// A short ACK must not be treated as a valid capability
					// block with uninitialized trailing bytes.
					if ((message->request & ~DP_AUX_I2C_MOT)
						== DP_AUX_NATIVE_READ && result != message->size)
						return B_IO_ERROR;
					if (message->buffer != NULL)
						memcpy(message->buffer, receiveBuffer + 1, result);
				}
				break;
			default:
				ERROR("%s: Unknown dp_aux_msg request!\n", __func__);
				return B_ERROR;
		}

		if (result == B_BUSY)
			continue;
		else if (result < B_OK)
			return result;

		switch (message->reply & DP_AUX_NATIVE_REPLY_MASK) {
			case DP_AUX_NATIVE_REPLY_ACK:
				return B_OK;
			case DP_AUX_NATIVE_REPLY_NACK:
				TRACE("%s: aux native reply nack\n", __func__);
				return B_IO_ERROR;
			case DP_AUX_NATIVE_REPLY_DEFER:
				TRACE("%s: aux reply defer received. Snoozing.\n", __func__);
				snooze(400);
				break;
			default:
				TRACE("%s: aux invalid native reply: 0x%02x\n", __func__,
					message->reply);
				return B_IO_ERROR;
		}
	}

	ERROR("%s: IO Error. %" B_PRIu8 " attempts\n", __func__, retry);
	return B_IO_ERROR;
}


status_t
Port::_ReadDpcd(uint32 address, uint8* buffer, size_t length)
{
	if (buffer == NULL || length == 0 || length > 16
		|| address > 0xfffff || length - 1 > 0xfffff - address)
		return B_BAD_VALUE;

	dp_aux_msg message;
	memset(&message, 0, sizeof(message));
	message.address = address;
	message.buffer = buffer;
	message.request = DP_AUX_NATIVE_READ;
	message.size = length;

	ssize_t result = _DpAuxTransfer(&message);
	if (result < B_OK)
		return (status_t)result;
	return B_OK;
}

status_t
Port::_WriteDpcd(uint32 address, const uint8* buffer, size_t length)
{
	if (buffer == NULL || length == 0 || length > 16
		|| address > 0xfffff || length - 1 > 0xfffff - address)
		return B_BAD_VALUE;

	dp_aux_msg message;
	memset(&message, 0, sizeof(message));
	message.address = address;
	message.buffer = (void*)buffer;
	message.request = DP_AUX_NATIVE_WRITE;
	message.size = length;

	// _DpAuxTransfer() handles native DEFER with bounded retries and
	// returns an error for NACK, timeout, or a failed AUX transaction.
	return (status_t)_DpAuxTransfer(&message);
}


ssize_t
Port::_DpAuxTransfer(uint8* transmitBuffer, uint8 transmitSize,
	uint8* receiveBuffer, uint8 receiveSize)
{
	addr_t channelControl;
	addr_t channelData[5];
	aux_channel channel = _DpAuxChannel();
	TRACE("%s: %s DpAuxChannel: 0x%x\n", __func__, PortName(), channel);
	if (gInfo->shared_info->device_type.Generation() >= 9
		|| (gInfo->shared_info->pch_info != INTEL_PCH_NONE && channel == AUX_CH_A)) {
		channelControl = DP_AUX_CH_CTL(channel);
		for (int i = 0; i < 5; i++)
			channelData[i] = DP_AUX_CH_DATA(channel, i);
	} else if (gInfo->shared_info->pch_info != INTEL_PCH_NONE) {
		channelControl = PCH_DP_AUX_CH_CTL(channel);
		for (int i = 0; i < 5; i++)
			channelData[i] = PCH_DP_AUX_CH_DATA(channel, i);
	} else {
		ERROR("Port::_DpAuxTransfer() unknown register config\n");
		return B_BUSY;
	}
	if (transmitSize > 20 || receiveSize > 20)
		return E2BIG;

	int tries = 0;
	while ((read32(channelControl) & INTEL_DP_AUX_CTL_BUSY) != 0) {
		if (tries++ == 3) {
			ERROR("%s: %s AUX channel is busy!\n", __func__, PortName());
			return B_BUSY;
		}
		snooze(1000);
	}

	uint32 sendControl = 0;
	if (gInfo->shared_info->device_type.Generation() >= 9) {
		sendControl = INTEL_DP_AUX_CTL_BUSY | INTEL_DP_AUX_CTL_DONE | INTEL_DP_AUX_CTL_INTERRUPT
			| INTEL_DP_AUX_CTL_TIMEOUT_ERROR | INTEL_DP_AUX_CTL_TIMEOUT_1600us | INTEL_DP_AUX_CTL_RECEIVE_ERROR
			| (transmitSize << INTEL_DP_AUX_CTL_MSG_SIZE_SHIFT) | INTEL_DP_AUX_CTL_FW_SYNC_PULSE_SKL(32)
			| INTEL_DP_AUX_CTL_SYNC_PULSE_SKL(32);
	} else {
		uint32 frequency = gInfo->shared_info->hw_cdclk;
		if (channel != AUX_CH_A)
			frequency = gInfo->shared_info->hraw_clock;
		uint32 aux_clock_divider = (frequency + 2000 / 2) / 2000;
		if (gInfo->shared_info->pch_info == INTEL_PCH_LPT && channel != AUX_CH_A)
			aux_clock_divider = 0x48; // or 0x3f
		uint32 timeout = INTEL_DP_AUX_CTL_TIMEOUT_400us;
		if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_BDW))
			timeout = INTEL_DP_AUX_CTL_TIMEOUT_600us;
		sendControl = INTEL_DP_AUX_CTL_BUSY | INTEL_DP_AUX_CTL_DONE | INTEL_DP_AUX_CTL_INTERRUPT
			| INTEL_DP_AUX_CTL_TIMEOUT_ERROR | timeout | INTEL_DP_AUX_CTL_RECEIVE_ERROR
			| (transmitSize << INTEL_DP_AUX_CTL_MSG_SIZE_SHIFT) | (3 << INTEL_DP_AUX_CTL_PRECHARGE_2US_SHIFT)
			| (aux_clock_divider << INTEL_DP_AUX_CTL_BIT_CLOCK_2X_SHIFT);
	}

	uint8 retry;
	uint32 status = 0;
	for (retry = 0; retry < 5; retry++) {
		for (uint8 i = 0; i < transmitSize;) {
			uint8 index = i / 4;
			uint32 data = ((uint32)transmitBuffer[i++]) << 24;
			if (i < transmitSize)
				data |= ((uint32)transmitBuffer[i++]) << 16;
			if (i < transmitSize)
				data |= ((uint32)transmitBuffer[i++]) << 8;
			if (i < transmitSize)
				data |= transmitBuffer[i++];
			write32(channelData[index], data);
		}
		write32(channelControl, sendControl);

		// wait 10 ms reading channelControl until INTEL_DP_AUX_CTL_BUSY
		status = wait_for_clear_status(channelControl, INTEL_DP_AUX_CTL_BUSY, 10000);
		if ((status & INTEL_DP_AUX_CTL_BUSY) != 0) {
			ERROR("%s: %s AUX channel stayed busy for 10000us!\n", __func__, PortName());
		}

		write32(channelControl, status | INTEL_DP_AUX_CTL_DONE | INTEL_DP_AUX_CTL_TIMEOUT_ERROR
			| INTEL_DP_AUX_CTL_RECEIVE_ERROR);
		if ((status & INTEL_DP_AUX_CTL_TIMEOUT_ERROR) != 0)
			continue;
		if ((status & INTEL_DP_AUX_CTL_RECEIVE_ERROR) != 0) {
			snooze(400);
			continue;
		}
		if ((status & INTEL_DP_AUX_CTL_DONE) != 0)
			goto done;
	}

	if ((status & INTEL_DP_AUX_CTL_DONE) == 0) {
		ERROR("%s: Busy Error. %" B_PRIu8 " attempts\n", __func__, retry);
		return B_BUSY;
	}
done:
	if ((status & INTEL_DP_AUX_CTL_RECEIVE_ERROR) != 0)
		return B_IO_ERROR;
	if ((status & INTEL_DP_AUX_CTL_TIMEOUT_ERROR) != 0)
		return B_TIMEOUT;

	uint8 bytes = (status & INTEL_DP_AUX_CTL_MSG_SIZE_MASK) >> INTEL_DP_AUX_CTL_MSG_SIZE_SHIFT;
	if (bytes == 0 || bytes > 20) {
		ERROR("%s: Status byte count incorrect %u\n", __func__, bytes);
		return B_BUSY;
	}
	if (bytes > receiveSize)
		bytes = receiveSize;
	for (uint8 i = 0; i < bytes;) {
		uint32 data = read32(channelData[i / 4]);
		receiveBuffer[i++] = data >> 24;
		if (i < bytes)
			receiveBuffer[i++] = data >> 16;
		if (i < bytes)
			receiveBuffer[i++] = data >> 8;
		if (i < bytes)
			receiveBuffer[i++] = data;
	}

	return bytes;
}


aux_channel
Port::_DpAuxChannel()
{
	uint32 foundIndex = 0;
	if (!_IsPortInVBT(&foundIndex))
		return AUX_CH_A;
	child_device_config& config = gInfo->shared_info->device_configs[foundIndex];
	switch (config.aux_channel) {
		case DP_AUX_B:
			return AUX_CH_B;
		case DP_AUX_C:
			return AUX_CH_C;
		case DP_AUX_D:
			return AUX_CH_D;
		case DP_AUX_E:
			return AUX_CH_E;
		case DP_AUX_F:
			return AUX_CH_F;
		default:
			return AUX_CH_A;
	}
}


// #pragma mark - Analog Port


AnalogPort::AnalogPort()
	:
	Port(INTEL_PORT_A, "Analog")
{
}


bool
AnalogPort::IsConnected()
{
	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		_PortRegister());
	return HasEDID();
}


addr_t
AnalogPort::_DDCRegister()
{
	// always fixed
	return INTEL_I2C_IO_A;
}


pipe_index
AnalogPort::PipePreference()
{
	// The 830M/830MG datasheet restricts the integrated analog port to
	// Pipe A. Reserve it before flexible DVO ports are assigned so that
	// a connected CRT cannot accidentally be attached to Pipe B.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_83x))
		return INTEL_PIPE_A;

	return Port::PipePreference();
}


addr_t
AnalogPort::_PortRegister()
{
	// always fixed
	return INTEL_ANALOG_PORT;
}


status_t
AnalogPort::ValidateDisplayMode(const display_mode& mode) const
{
	status_t status = Port::ValidateDisplayMode(mode);
	if (status != B_OK)
		return status;

	display_timing timing = mode.timing;
	pll_divisors divisors;
	return compute_pll_divisors(&timing, &divisors, false)
		? B_OK : B_BAD_VALUE;
}


status_t
AnalogPort::SetDisplayMode(display_mode* target, uint32 colorMode)
{
	CALLED();
	if (target == NULL)
		return B_BAD_VALUE;

	TRACE("%s: %s %dx%d\n", __func__, PortName(), target->timing.h_display,
		target->timing.v_display);

	if (fPipe == NULL) {
		ERROR("%s: Setting display mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	// Resolve the PLL before touching the panel fitter or training FDI.
	// An impossible pixel clock must not leave the display link partially
	// reconfigured.
	pll_divisors divisors;
	if (!compute_pll_divisors(&target->timing, &divisors, false)) {
		ERROR("%s: no valid PLL configuration for requested pixel clock\n",
			__func__);
		return B_BAD_VALUE;
	}

	// Validate and establish FDI before changing the panel fitter or pipe.
	status_t linkStatus = configure_fdi_link(fPipe, target->timing);
	if (linkStatus != B_OK) {
		ERROR("%s: FDI setup failed for %s (%" B_PRId32 ")\n",
			__func__, PortName(), linkStatus);
		return linkStatus;
	}
	PanelFitter* fitter = fPipe->PFT();
	if (fitter != NULL)
		fitter->Enable(target->timing);

	uint32 extraPLLFlags = 0;
	if (gInfo->shared_info->device_type.Generation() >= 3)
		extraPLLFlags |= DISPLAY_PLL_MODE_NORMAL;

	// Program general pipe config
	fPipe->Configure(target);

	// Program pipe PLL's
	fPipe->ConfigureClocks(divisors, target->timing.pixel_clock, extraPLLFlags);

	write32(_PortRegister(), (read32(_PortRegister())
		& ~(DISPLAY_MONITOR_POLARITY_MASK | DISPLAY_MONITOR_VGA_POLARITY))
		| ((target->timing.flags & B_POSITIVE_HSYNC) != 0
			? DISPLAY_MONITOR_POSITIVE_HSYNC : 0)
		| ((target->timing.flags & B_POSITIVE_VSYNC) != 0
			? DISPLAY_MONITOR_POSITIVE_VSYNC : 0));

	// Program target display mode
	fPipe->ConfigureTimings(target);

	// Set fCurrentMode to our set display mode
	memcpy(&fCurrentMode, target, sizeof(display_mode));

	return B_OK;
}


// #pragma mark - LVDS Panel


LVDSPort::LVDSPort()
	:
	Port(INTEL_PORT_C, "LVDS")
{
	// Always unlock LVDS port as soon as we start messing with it.
	uint32 panelControl = INTEL_PANEL_CONTROL;
	if (gInfo->shared_info->pch_info != INTEL_PCH_NONE) {
		// FIXME writing there results in black screen on SandyBridge
		return;
		// panelControl = PCH_PANEL_CONTROL;
	}
	write32(panelControl, read32(panelControl) | PANEL_REGISTER_UNLOCK);
}


pipe_index
LVDSPort::PipePreference()
{
	CALLED();
	// Older devices have hardcoded pipe/port mappings, so just use that
	if (gInfo->shared_info->device_type.Generation() < 4)
		return INTEL_PIPE_B;

	// Ideally we could just return INTEL_PIPE_ANY for the newer devices, but
	// this doesn't quite work yet.

	// On SandyBridge and later, there is a transcoder C. On SandyBridge at least
	// that can't be used by the LVDS port (but A and B would be fine).
	// On Ibex Point, SandyBridge and IvyBridge (tested) changing pipes does not
	// work yet.
	// Notes:
	// - Switching Pipes only works reliably when a 'full modeswitch' is executed
	//   (FDI training) so we have to reuse the BIOS preset setup always for now.
	// - The BIOSes seen sofar do not use PIPE C by default.
	// - The BIOSes seen sofar program transcoder A to PIPE A, etc.
	// - Later devices add a pipe C alongside the added transcoder C.

	// FIXME How's this setup in newer gens? Currently return Pipe B fixed there..
	if (gInfo->shared_info->device_type.Generation() <= 7) {
		uint32 portState = read32(_PortRegister());
		if (gInfo->shared_info->pch_info == INTEL_PCH_CPT) {
			portState &= PORT_TRANS_SEL_MASK;
			if (portState == PORT_TRANS_B_SEL_CPT)
				return INTEL_PIPE_B;
			else
				return INTEL_PIPE_A;
		} else {
			if (portState & DISPLAY_MONITOR_PIPE_B)
				return INTEL_PIPE_B;
			else
				return INTEL_PIPE_A;
		}
	}

	return INTEL_PIPE_B;
}


bool
LVDSPort::IsConnected()
{
	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		_PortRegister());

	if (gInfo->shared_info->pch_info != INTEL_PCH_NONE) {
		uint32 registerValue = read32(_PortRegister());
		// there's a detection bit we can use
		if ((registerValue & PCH_LVDS_DETECTED) == 0) {
			TRACE("LVDS: Not detected\n");
			return false;
		}
		// TODO: Skip if eDP support
	} else if (gInfo->shared_info->device_type.Generation() <= 4) {
		// Older generations don't have LVDS detection. If not mobile skip.
		if (!gInfo->shared_info->device_type.IsMobile()) {
			TRACE("LVDS: Skipping LVDS detection due to gen and not mobile\n");
			return false;
		}
		// If mobile, try to grab EDID
		// Linux seems to look at lid status for LVDS port detection
		// If we don't get EDID, we can use vbios native mode or vesa?
		if (!HasEDID()) {
			if (gInfo->shared_info->has_vesa_edid_info) {
				TRACE("LVDS: Using VESA edid info\n");
				memcpy(&fEDIDInfo, &gInfo->shared_info->vesa_edid_info,
					sizeof(edid1_info));
				if (fEDIDState != B_OK) {
					fEDIDState = B_OK;
					// HasEDID now true
					edid_dump(&fEDIDInfo);
				}
			} else if (gInfo->shared_info->got_vbt) {
				TRACE("LVDS: No EDID, but force enabled as we have a VBT\n");
				return true;
			} else {
				TRACE("LVDS: Couldn't find any valid EDID!\n");
				return false;
			}
		}
	}

	// Try getting EDID, as the LVDS port doesn't overlap with anything else,
	// we don't run the risk of getting someone else's data.
	return HasEDID();
}


addr_t
LVDSPort::_DDCRegister()
{
	// always fixed
	return INTEL_I2C_IO_C;
}


addr_t
LVDSPort::_PortRegister()
{
	// always fixed
	return INTEL_DIGITAL_LVDS_PORT;
}


status_t
LVDSPort::ValidateDisplayMode(const display_mode& mode) const
{
	status_t status = Port::ValidateDisplayMode(mode);
	if (status != B_OK)
		return status;

	// Match SetDisplayMode()'s hardware timing selection without changing
	// panel, pipe, PLL, or FDI state. A scaled mode is driven at the VBT
	// native panel timing; otherwise the requested timing is used.
	display_timing hardwareTarget = mode.timing;
	if (gInfo->shared_info->device_type.Generation() <= 6
		&& gInfo->shared_info->device_type.Generation() >= 3
		&& gInfo->shared_info->got_vbt) {
		const display_timing& panelTiming = gInfo->shared_info->panel_timing;
		if (panelTiming.h_display == 0 || panelTiming.v_display == 0
			|| panelTiming.pixel_clock == 0)
			return B_BAD_DATA;

		if (panelTiming.h_display != mode.timing.h_display
			|| panelTiming.v_display != mode.timing.v_display)
			hardwareTarget = panelTiming;
	}

	// The native VBT timing is also a hardware mode and must pass the
	// same geometry and cached monitor-range checks as the requested mode.
	display_mode hardwareMode = mode;
	hardwareMode.timing = hardwareTarget;
	status = Port::ValidateDisplayMode(hardwareMode);
	if (status != B_OK)
		return status;

	pll_divisors divisors;
	return compute_pll_divisors(&hardwareTarget, &divisors, true)
		? B_OK : B_BAD_VALUE;
}


status_t
LVDSPort::SetDisplayMode(display_mode* target, uint32 colorMode)
{
	CALLED();
	if (target == NULL) {
		ERROR("%s: Invalid target mode passed!\n", __func__);
		return B_ERROR;
	}

	TRACE("%s: %s-%d %dx%d\n", __func__, PortName(), PortIndex(),
		target->timing.h_display, target->timing.v_display);

	if (fPipe == NULL) {
		ERROR("%s: Setting display mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	addr_t panelControl = INTEL_PANEL_CONTROL;
	addr_t panelStatus = INTEL_PANEL_STATUS;
	if (gInfo->shared_info->pch_info != INTEL_PCH_NONE) {
		panelControl = PCH_PANEL_CONTROL;
		panelStatus = PCH_PANEL_STATUS;
	}


	// For LVDS panels, we may need to set the timings according to the panel
	// native video mode, and let the panel fitter do the scaling. But the
	// place where the scaling happens varies accross generations of devices.
	display_timing hardwareTarget;
	bool needsScaling = false;

	// TODO figure out how it's done (or if we need to configure something at
	// all) for other generations
	if (gInfo->shared_info->device_type.Generation() <= 6
		&& gInfo->shared_info->device_type.Generation() >= 3
		&& gInfo->shared_info->got_vbt) {
		// Set vbios hardware panel mode as base
		hardwareTarget = gInfo->shared_info->panel_timing;

		if (hardwareTarget.h_display == target->timing.h_display
				&& hardwareTarget.v_display == target->timing.v_display) {
			// We are setting the native video mode, nothing special to do
			// Note: this means refresh and timing might vary according to requested mode.
			hardwareTarget = target->timing;
			TRACE("%s: Setting LVDS to native resolution at %" B_PRIu32 "Hz\n", __func__,
				hardwareTarget.pixel_clock * 1000 / (hardwareTarget.h_total * hardwareTarget.v_total));
		} else {
			// We need to enable the panel fitter
			TRACE("%s: Hardware mode will actually be %dx%d at %" B_PRIu32 "Hz\n", __func__,
				hardwareTarget.h_display, hardwareTarget.v_display,
				hardwareTarget.pixel_clock * 1000 / (hardwareTarget.h_total * hardwareTarget.v_total));

			// FIXME we should also get the refresh frequency from the target
			// mode, and then "sanitize" the resulting mode we made up.
			needsScaling = true;
		}
	} else {
		TRACE("Setting LVDS mode without VBT info or on unhandled hardware "
			"generation, scaling may not work\n");
		// We don't have VBT data, try to set the requested mode directly
		// and hope for the best
		hardwareTarget = target->timing;
	}

	// Validate the actual panel timing before changing the panel fitter or FDI.
	// For scaled modes this is the VBT native timing.
	pll_divisors divisors;
	if (!compute_pll_divisors(&hardwareTarget, &divisors, true)) {
		ERROR("%s: no valid LVDS PLL configuration for requested pixel clock\n",
			__func__);
		return B_BAD_VALUE;
	}

	// Validate and establish FDI before powering down or reconfiguring
	// the panel. Keep the existing panel state if link setup fails.
	status_t linkStatus = configure_fdi_link(fPipe, hardwareTarget);
	if (linkStatus != B_OK) {
		ERROR("%s: FDI setup failed for %s (%" B_PRId32 ")\n",
			__func__, PortName(), linkStatus);
		return linkStatus;
	}
	if (gInfo->shared_info->device_type.Generation() != 4) {
		// TODO not needed on any generation if we are using the panel fitter
		// Power off Panel
		write32(panelControl,
			read32(panelControl) & ~PANEL_CONTROL_POWER_TARGET_ON);
		read32(panelControl);

		if (!wait_for_clear(panelStatus, PANEL_STATUS_POWER_ON, 1000)) {
			ERROR("%s: %s didn't power off within 1000ms!\n", __func__,
				PortName());
		}
	}

	PanelFitter* fitter = fPipe->PFT();
	if (fitter != NULL)
		fitter->Enable(hardwareTarget);


	uint32 lvds = read32(_PortRegister())
		| LVDS_PORT_EN | LVDS_A0A2_CLKA_POWER_UP;

	if (gInfo->shared_info->device_type.Generation() == 4) {
		// LVDS_A3_POWER_UP == 24bpp
		// otherwise, 18bpp
		if ((lvds & LVDS_A3_POWER_MASK) != LVDS_A3_POWER_UP)
			lvds |= LVDS_18BIT_DITHER;
	}

	// LVDS on PCH needs set before display enable
	if (gInfo->shared_info->pch_info == INTEL_PCH_CPT) {
		lvds &= ~PORT_TRANS_SEL_MASK;
		if (fPipe->Index() == INTEL_PIPE_A)
			lvds |= PORT_TRANS_A_SEL_CPT;
		else
			lvds |= PORT_TRANS_B_SEL_CPT;
	}

	// Set the B0-B3 data pairs corresponding to whether we're going to
	// set the DPLLs for dual-channel mode or not.
	if (divisors.p2 == 5 || divisors.p2 == 7) {
		TRACE("LVDS: dual channel\n");
		lvds |= LVDS_B0B3_POWER_UP | LVDS_CLKB_POWER_UP;
	} else {
		TRACE("LVDS: single channel\n");
		lvds &= ~(LVDS_B0B3_POWER_UP | LVDS_CLKB_POWER_UP);
	}

	// LVDS port control moves polarity bits because Intel hates you.
	// Set LVDS sync polarity
	lvds &= ~(LVDS_HSYNC_POLARITY | LVDS_VSYNC_POLARITY);

	// set on - polarity.
	if ((target->timing.flags & B_POSITIVE_HSYNC) == 0)
		lvds |= LVDS_HSYNC_POLARITY;
	if ((target->timing.flags & B_POSITIVE_VSYNC) == 0)
		lvds |= LVDS_VSYNC_POLARITY;

	TRACE("%s: LVDS Write: 0x%" B_PRIx32 "\n", __func__, lvds);
	write32(_PortRegister(), lvds);
	read32(_PortRegister());

	uint32 extraPLLFlags = 0;

	// DPLL mode LVDS for i915+
	if (gInfo->shared_info->device_type.Generation() >= 3)
		extraPLLFlags |= DISPLAY_PLL_MODE_LVDS | DISPLAY_PLL_2X_CLOCK;

	// Program general pipe config
	fPipe->Configure(target);

	// Program pipe PLL's (using the hardware mode timings, since that's what
	// the PLL is used for)
	fPipe->ConfigureClocks(divisors, hardwareTarget.pixel_clock,
		extraPLLFlags);

	if (gInfo->shared_info->device_type.Generation() != 4) {
		// G45: no need to power the panel off
		// Power on Panel
		write32(panelControl,
			read32(panelControl) | PANEL_CONTROL_POWER_TARGET_ON);
		read32(panelControl);

		if (!wait_for_set(panelStatus, PANEL_STATUS_POWER_ON, 1000)) {
			ERROR("%s: %s didn't power on within 1000us!\n", __func__,
				PortName());
		}
	}

	// Program target display mode
	fPipe->ConfigureTimings(target, !needsScaling);

	if (needsScaling) {
		if (gInfo->shared_info->device_type.Generation() <= 4) {
			// Enable panel fitter in automatic mode. It will figure out
			// the scaling ratios automatically.
			uint32 panelFitterControl = read32(INTEL_PANEL_FIT_CONTROL);
			panelFitterControl |= PANEL_FITTER_ENABLED;
			panelFitterControl &= ~(PANEL_FITTER_SCALING_MODE_MASK
				| PANEL_FITTER_PIPE_MASK);
			panelFitterControl |= PANEL_FITTER_PIPE_B;
			// LVDS is always on pipe B.
			write32(INTEL_PANEL_FIT_CONTROL, panelFitterControl);
		}
		// TODO do we need to do anything on later generations?
	} else {
		if (gInfo->shared_info->device_type.Generation() == 4
			|| gInfo->shared_info->device_type.Generation() == 3) {
			// Bypass the panel fitter
			uint32 panelFitterControl = read32(INTEL_PANEL_FIT_CONTROL);
			panelFitterControl &= ~PANEL_FITTER_ENABLED;
			write32(INTEL_PANEL_FIT_CONTROL, panelFitterControl);
		} else {
			// We don't need to do anything more for later generations, the
			// scaling is handled at the transcoder level. We may want to
			// configure dithering, but the code below ignores the previous
			// value in the register and may mess things up so we should do
			// this in a safeer way. For now, assume the BIOS did the right
			// thing.
#if 0
			// Disable panel fitting, but enable 8 to 6-bit dithering
			write32(INTEL_PANEL_FIT_CONTROL, 0x4);
				// TODO: do not do this if the connected panel is 24-bit
				// (I don't know how to detect that)
#endif
		}
	}

	// Set fCurrentMode to our set display mode
	memcpy(&fCurrentMode, target, sizeof(display_mode));

	return B_OK;
}


// #pragma mark - DVI/SDVO/generic


DigitalPort::DigitalPort(port_index index, const char* baseName)
	:
	Port(index, baseName)
{
}


bool
DigitalPort::IsConnected()
{
	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		_PortRegister());

	// As this port overlaps with pretty much everything, this must be called
	// after having ruled out all other port types.
	return HasEDID();
}


addr_t
DigitalPort::_DDCRegister()
{
	//TODO: IS BROXTON, B = B, C = C, D = NIL
	switch (PortIndex()) {
		case INTEL_PORT_B:
			return INTEL_I2C_IO_E;
		case INTEL_PORT_C:
			return INTEL_I2C_IO_D;
		case INTEL_PORT_D:
			return INTEL_I2C_IO_F;
		default:
			return 0;
	}

	return 0;
}


addr_t
DigitalPort::_PortRegister()
{
	switch (PortIndex()) {
		case INTEL_PORT_A:
			return INTEL_DIGITAL_PORT_A;
		case INTEL_PORT_B:
			return INTEL_DIGITAL_PORT_B;
		case INTEL_PORT_C:
			return INTEL_DIGITAL_PORT_C;
		default:
			return 0;
	}
	return 0;
}


status_t
DigitalPort::ValidateDisplayMode(const display_mode& mode) const
{
	status_t status = Port::ValidateDisplayMode(mode);
	if (status != B_OK)
		return status;

	display_timing timing = mode.timing;
	pll_divisors divisors;
	return compute_pll_divisors(&timing, &divisors, false)
		? B_OK : B_BAD_VALUE;
}


status_t
DigitalPort::SetDisplayMode(display_mode* target, uint32 colorMode)
{
	CALLED();
	if (target == NULL)
		return B_BAD_VALUE;

	TRACE("%s: %s %dx%d\n", __func__, PortName(), target->timing.h_display,
		target->timing.v_display);

	if (fPipe == NULL) {
		ERROR("%s: Setting display mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	// Resolve the PLL before touching the panel fitter or training FDI.
	// An impossible pixel clock must not leave the display link partially
	// reconfigured.
	pll_divisors divisors;
	if (!compute_pll_divisors(&target->timing, &divisors, false)) {
		ERROR("%s: no valid PLL configuration for requested pixel clock\n",
			__func__);
		return B_BAD_VALUE;
	}

	// Validate and establish FDI before changing the panel fitter or pipe.
	status_t linkStatus = configure_fdi_link(fPipe, target->timing);
	if (linkStatus != B_OK) {
		ERROR("%s: FDI setup failed for %s (%" B_PRId32 ")\n",
			__func__, PortName(), linkStatus);
		return linkStatus;
	}
	PanelFitter* fitter = fPipe->PFT();
	if (fitter != NULL)
		fitter->Enable(target->timing);


	uint32 extraPLLFlags = 0;
	if (gInfo->shared_info->device_type.Generation() >= 3)
		extraPLLFlags |= DISPLAY_PLL_MODE_NORMAL | DISPLAY_PLL_2X_CLOCK;

	// Program general pipe config
	fPipe->Configure(target);

	// Program pipe PLL's
	fPipe->ConfigureClocks(divisors, target->timing.pixel_clock,
		extraPLLFlags, gInfo->shared_info->device_type.Generation() == 2);

	// Program target display mode
	fPipe->ConfigureTimings(target);

	// Set fCurrentMode to our set display mode
	memcpy(&fCurrentMode, target, sizeof(display_mode));

	return B_OK;
}


// #pragma mark - LVDS Panel
// #pragma mark - HDMI


HDMIPort::HDMIPort(port_index index)
	:
	DigitalPort(index, "HDMI")
{
}


bool
HDMIPort::IsConnected()
{
	if (!gInfo->shared_info->device_type.SupportsHDMI())
		return false;

	addr_t portRegister = _PortRegister();
	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		portRegister);

	if (portRegister == 0)
		return false;

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0) {
		// check VBT mapping
		if (!_IsPortInVBT()) {
			TRACE("%s: %s: port not found in VBT\n", __func__, PortName());
			return false;
		} else
			TRACE("%s: %s: port found in VBT\n", __func__, PortName());
	}

	//Notes:
	//- DISPLAY_MONITOR_PORT_DETECTED does only tell you *some* sort of digital display is
	//  connected to the port *if* you have the AUX channel stuff under power. It does not
	//  tell you which -type- of digital display is connected.
	//- Since we rely on the BIOS anyway, let's just use the conclusions it made for us :)
	//  Beware though: set_display_power_mode() uses this DISPLAY_MONITOR_PORT_ENABLED bit
	//  for DPMS as well. So we should better buffer our findings here for i.e. possible
	//  accelerant clones starting up. For DPMS there's currently no problem as this bit
	//  is only programmed for LVDS, DVI and VGA while we detect presence only for DP and HDMI.
	//
	//if ((read32(portRegister) & DISPLAY_MONITOR_PORT_DETECTED) == 0)
	if ((read32(portRegister) & DISPLAY_MONITOR_PORT_ENABLED) == 0)
		return false;

	return HasEDID();
}


addr_t
HDMIPort::_PortRegister()
{
	// on PCH there's an additional port sandwiched in
	bool hasPCH = (gInfo->shared_info->pch_info != INTEL_PCH_NONE);
	bool fourthGen = gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV);

	switch (PortIndex()) {
		case INTEL_PORT_B:
			if (fourthGen)
				return GEN4_HDMI_PORT_B;
			return hasPCH ? PCH_HDMI_PORT_B : INTEL_HDMI_PORT_B;
		case INTEL_PORT_C:
			if (fourthGen)
				return GEN4_HDMI_PORT_C;
			return hasPCH ? PCH_HDMI_PORT_C : INTEL_HDMI_PORT_C;
		case INTEL_PORT_D:
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV))
				return CHV_HDMI_PORT_D;
			return hasPCH ? PCH_HDMI_PORT_D : 0;
		default:
			return 0;
		}

	return 0;
}


// #pragma mark - DisplayPort


DisplayPort::DisplayPort(port_index index, const char* baseName)
	:
	Port(index, baseName)
{
}


pipe_index
DisplayPort::PipePreference()
{
	CALLED();
	if (gInfo->shared_info->device_type.Generation() <= 4)
		return INTEL_PIPE_ANY;

	// Notes:
	// - The BIOSes seen sofar do not use PIPE C by default.
	// - Looks like BIOS selected Transcoder (A,B,C) is not always same as selected Pipe (A,B,C)
	//   so these should probably be handled seperately. For now this is OK as we don't touch
	//   the pipe for DisplayPort, only the transcoder..
	uint32 TranscoderPort = INTEL_TRANS_DP_PORT_NONE;
	switch (PortIndex()) {
		case INTEL_PORT_A:
			if (gInfo->shared_info->device_type.Generation() == 6) {
				if (((read32(INTEL_DISPLAY_PORT_A) & INTEL_DISP_PORTA_SNB_PIPE_MASK)
					>> INTEL_DISP_PORTA_SNB_PIPE_SHIFT) == INTEL_DISP_PORTA_SNB_PIPE_A) {
					return INTEL_PIPE_A;
				} else {
					return INTEL_PIPE_B;
				}
			}
			if (gInfo->shared_info->device_type.Generation() == 7) {
				uint32 Pipe = (read32(INTEL_DISPLAY_PORT_A) & INTEL_DISP_PORTA_IVB_PIPE_MASK)
					>> INTEL_DISP_PORTA_IVB_PIPE_SHIFT;
				switch (Pipe) {
					case INTEL_DISP_PORTA_IVB_PIPE_A:
						return INTEL_PIPE_A;
					case INTEL_DISP_PORTA_IVB_PIPE_B:
						return INTEL_PIPE_B;
					case INTEL_DISP_PORTA_IVB_PIPE_C:
						return INTEL_PIPE_C;
					default:
						return INTEL_PIPE_ANY;
				}
			}
			return INTEL_PIPE_ANY;
		case INTEL_PORT_B:
			TranscoderPort = INTEL_TRANS_DP_PORT_B;
			break;
		case INTEL_PORT_C:
			TranscoderPort = INTEL_TRANS_DP_PORT_C;
			break;
		case INTEL_PORT_D:
			TranscoderPort = INTEL_TRANS_DP_PORT_D;
			break;
		default:
			return INTEL_PIPE_ANY;
	}

	for (uint32 Transcoder = 0; Transcoder < 3; Transcoder++) {
		if ((read32(INTEL_TRANSCODER_A_DP_CTL + (Transcoder << 12)) & INTEL_TRANS_DP_PORT_MASK) ==
			INTEL_TRANS_DP_PORT(TranscoderPort)) {
			switch (Transcoder) {
				case 0:
					return INTEL_PIPE_A;
				case 1:
					return INTEL_PIPE_B;
				case 2:
					return INTEL_PIPE_C;
			}
		}
	}

	return INTEL_PIPE_ANY;
}


status_t
DisplayPort::SetPipe(Pipe* pipe)
{
	CALLED();

	if (pipe == NULL) {
		ERROR("%s: Invalid pipe provided!\n", __PRETTY_FUNCTION__);
		return B_ERROR;
	}

	// TODO: UnAssignPipe?  This likely needs reworked a little
	if (fPipe != NULL) {
		ERROR("%s: Can't reassign display pipe (yet)\n", __PRETTY_FUNCTION__);
		return B_ERROR;
	}

	// generation 3/4/5 gfx have no eDP ports.
	// generation 6 gfx SandyBridge/SNB uses one bit (b30) on the eDP port.
	// generation 7 gfx IvyBridge/IVB uses 2 bits (b29-30) on the eDP port.
	// on all other DP ports pipe selections works differently (indirect).
	// fixme: implement..
	TRACE("%s: Assuming pipe %d is assigned by BIOS to port %d (fixme)\n", __PRETTY_FUNCTION__,
		pipe->Index(), PortIndex());

	fPipe = pipe;

	if (fPipe == NULL)
		return B_NO_MEMORY;

	// Disable display pipe until modesetting enables it
	if (fPipe->IsEnabled())
		fPipe->Enable(false);

	return B_OK;
}


status_t
DisplayPort::SetupI2c(i2c_bus *bus)
{
	CALLED();

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0) {
		if (!_IsDisplayPortInVBT())
			return Port::SetupI2c(bus);
	}

	return _SetupDpAuxI2c(bus);
}


bool
DisplayPort::IsConnected()
{
	addr_t portRegister = _PortRegister();

	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		portRegister);

	if (portRegister == 0)
		return false;

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0) {
		// check VBT mapping
		if (!_IsPortInVBT()) {
			TRACE("%s: %s: port not found in VBT\n", __func__, PortName());
			return false;
		} else
			TRACE("%s: %s: port found in VBT\n", __func__, PortName());
	}

	//Notes:
	//- DISPLAY_MONITOR_PORT_DETECTED does only tell you *some* sort of digital display is
	//  connected to the port *if* you have the AUX channel stuff under power. It does not
	//  tell you which -type- of digital display is connected.
	//- Since we rely on the BIOS anyway, let's just use the conclusions it made for us :)
	//  Beware though: set_display_power_mode() uses this DISPLAY_MONITOR_PORT_ENABLED bit
	//  for DPMS as well. So we should better buffer our findings here for i.e. possible
	//  accelerant clones starting up. For DPMS there's currently no problem as this bit
	//  is only programmed for LVDS, DVI and VGA while we detect presence only for DP and HDMI.
	//
	//if ((read32(portRegister) & DISPLAY_MONITOR_PORT_DETECTED) == 0) {
	if ((read32(portRegister) & DISPLAY_MONITOR_PORT_ENABLED) == 0) {
		TRACE("%s: %s link not detected\n", __func__, PortName());
		return false;
	}

	TRACE("%s: %s link detected\n", __func__, PortName());
	bool edidDetected = HasEDID();

	// On laptops we always have an internal panel.. (this is on the eDP port)
	if ((gInfo->shared_info->device_type.IsMobile() || _IsEDPPort())
		&& (PortIndex() == INTEL_PORT_A) && !edidDetected) {
		if (gInfo->shared_info->has_vesa_edid_info) {
			TRACE("%s: Laptop. Using VESA edid info\n", __func__);
			memcpy(&fEDIDInfo, &gInfo->shared_info->vesa_edid_info,
				sizeof(edid1_info));
			if (fEDIDState != B_OK) {
				fEDIDState = B_OK;
				// HasEDID now true
				edid_dump(&fEDIDInfo);
			}
			return true;
		} else if (gInfo->shared_info->got_vbt) {
			TRACE("%s: Laptop. No EDID, but force enabled as we have a VBT\n", __func__);
			return true;
		}
	}

	//since EDID is not correctly implemented yet for this connection type we'll do without it for now
	//return HasEDID();
	return true;
}


addr_t
DisplayPort::_DDCRegister()
{
	return 0;
}


addr_t
DisplayPort::_PortRegister()
{
	// There are 6000 lines of intel linux code probing DP registers
	// to properly detect DP vs eDP to then in-turn properly figure out
	// what is DP and what is HDMI. It only takes 3 lines to
	// ignore DisplayPort on ValleyView / CherryView

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV)
		|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV)) {
		ERROR("TODO: DisplayPort on ValleyView / CherryView");
		return 0;
	}

	// Intel, are humans even involved anymore?
	// This is a lot more complex than this code makes it look. (see defines)
	// INTEL_DISPLAY_PORT_X moves around a lot based on PCH
	// except on ValleyView and CherryView.
	switch (PortIndex()) {
		case INTEL_PORT_A:
			return INTEL_DISPLAY_PORT_A;
		case INTEL_PORT_B:
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV))
				return VLV_DISPLAY_PORT_B;
			return INTEL_DISPLAY_PORT_B;
		case INTEL_PORT_C:
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV))
				return VLV_DISPLAY_PORT_C;
			return INTEL_DISPLAY_PORT_C;
		case INTEL_PORT_D:
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_CHV))
				return CHV_DISPLAY_PORT_D;
			else if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_VLV))
				return 0;
			return INTEL_DISPLAY_PORT_D;
		default:
			return 0;
	}

	return 0;
}


status_t
DisplayPort::_ValidateSinkLink(uint8 linkRate, uint8 lanes)
{
	// DPCD 0x00000..0x00002: revision, maximum link rate, maximum lane
	// count. Link-rate values are the DP 1.x bandwidth codes (0x06 =
	// 1.62 Gbit/s, 0x0a = 2.70 Gbit/s). Read all three bytes in one
	// native AUX transaction; a missing/short response is not a valid
	// capability report and must not be treated as unlimited capability.
	uint8 capabilities[3] = {0, 0, 0};
	status_t status = _ReadDpcd(0x00000, capabilities, sizeof(capabilities));
	if (status != B_OK) {
		ERROR("%s: %s unable to read sink DPCD capabilities (%" B_PRId32 ")\n",
			__func__, PortName(), status);
		return status;
	}

	uint8 sinkLanes = capabilities[2] & 0x1f;
	bool validLaneCount = sinkLanes == 1 || sinkLanes == 2 || sinkLanes == 4;
	if (capabilities[0] < 0x10 || capabilities[1] < linkRate
		|| sinkLanes < lanes || !validLaneCount) {
		ERROR("%s: %s sink link capability insufficient (rate 0x%02x, lanes %u; "
			"need rate 0x%02x, lanes %u)\n", __func__, PortName(),
			capabilities[1], sinkLanes, linkRate, lanes);
		return B_NOT_SUPPORTED;
	}

	return B_OK;
}


status_t
DisplayPort::_SetPortLinkGen4(const display_timing& timing)
{
	if (timing.pixel_clock == 0)
		return B_BAD_VALUE;

	// The legacy Gen4 path programs a fixed 2.70 Gbit/s, four-lane link.
	// Until dynamic link-rate/lane programming is implemented, reject sinks
	// that do not advertise this exact minimum capability instead of
	// calculating M/N values for a link the receiver cannot accept.
	status_t capabilityStatus = _ValidateSinkLink(0x0a, 4);
	if (capabilityStatus != B_OK)
		return capabilityStatus;

	uint32 linkBandwidth = 270000; // kHz
	uint32 fPipeOffset = 0;
	if (fPipe->Index() == INTEL_PIPE_B)
		fPipeOffset = 0x1000;

	TRACE("%s: DP M1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_DATA_M + fPipeOffset));
	TRACE("%s: DP N1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_DATA_N + fPipeOffset));
	TRACE("%s: DP M1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_LINK_M + fPipeOffset));
	TRACE("%s: DP N1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_LINK_N + fPipeOffset));

	uint32 bitsPerPixel = 24;	// Legacy path is fixed at 8 bpc RGB.
	uint32 lanes = 4;			// Legacy path is fixed at four lanes.

	// Reserve 5% for spread-spectrum clock tolerance and account for the
	// 8b/10b link encoding. Do not program M/N for a mode that exceeds the
	// fixed source/sink link capacity.
	uint64 requiredBits = (uint64)timing.pixel_clock * bitsPerPixel * 21;
	requiredBits = (requiredBits + 19) / 20;
	uint64 availableBits = (uint64)lanes * linkBandwidth * 8;
	if (requiredBits > availableBits)
		return B_NOT_SUPPORTED;

	//Setup Data M/N
	uint64 linkspeed = lanes * linkBandwidth * 8;
	uint64 ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	uint64 ret_m = timing.pixel_clock * ret_n * bitsPerPixel / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	//Set TU size bits (to default, max) before link training so that error detection works
	write32(INTEL_PIPE_A_DATA_M + fPipeOffset, ret_m | FDI_PIPE_MN_TU_SIZE_MASK);
	write32(INTEL_PIPE_A_DATA_N + fPipeOffset, ret_n);

	//Setup Link M/N
	linkspeed = linkBandwidth;
	ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	ret_m = timing.pixel_clock * ret_n / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	write32(INTEL_PIPE_A_LINK_M + fPipeOffset, ret_m);
	//Writing Link N triggers all four registers to be activated also (on next VBlank)
	write32(INTEL_PIPE_A_LINK_N + fPipeOffset, ret_n);

	TRACE("%s: DP M1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_DATA_M + fPipeOffset));
	TRACE("%s: DP N1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_DATA_N + fPipeOffset));
	TRACE("%s: DP M1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_LINK_M + fPipeOffset));
	TRACE("%s: DP N1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_PIPE_A_LINK_N + fPipeOffset));

	return B_OK;
}


status_t
DisplayPort::_SetPortLinkGen6(const display_timing& timing)
{
	if (timing.pixel_clock == 0)
		return B_BAD_VALUE;

	// Sandy Bridge / Ivy Bridge DP currently uses a fixed 2.70 Gbit/s link.
	// Validate the sink against the active source lane count before writing
	// M/N registers. Dynamic 1.62/2.70 selection is not implemented yet.
	uint32 lanes = ((read32(_PortRegister()) & INTEL_DISP_PORT_WIDTH_MASK)
		>> INTEL_DISP_PORT_WIDTH_SHIFT) + 1;
	if (lanes == 0 || lanes > 4)
		return B_BAD_DATA;
	status_t capabilityStatus = _ValidateSinkLink(0x0a, lanes);
	if (capabilityStatus != B_OK)
		return capabilityStatus;

	uint32 linkBandwidth = 270000; // kHz
	TRACE("%s: DP link reference clock is %gMhz\n", __func__, linkBandwidth / 1000.0f);

	uint32 fPipeOffset = 0;
	switch (fPipe->Index()) {
		case INTEL_PIPE_B:
			fPipeOffset = 0x1000;
			break;
		case INTEL_PIPE_C:
			fPipeOffset = 0x2000;
			break;
		default:
			break;
	}

	TRACE("%s: DP M1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_DATA_M1 + fPipeOffset));
	TRACE("%s: DP N1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_DATA_N1 + fPipeOffset));
	TRACE("%s: DP M1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_LINK_M1 + fPipeOffset));
	TRACE("%s: DP N1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_LINK_N1 + fPipeOffset));

	uint32 bitsPerPixel =
		(read32(INTEL_TRANSCODER_A_DP_CTL + fPipeOffset) & INTEL_TRANS_DP_BPC_MASK) >> INTEL_TRANS_DP_COLOR_SHIFT;
	switch (bitsPerPixel) {
		case PIPE_DDI_8BPC:
			bitsPerPixel = 24;
			break;
		case PIPE_DDI_10BPC:
			bitsPerPixel = 30;
			break;
		case PIPE_DDI_6BPC:
			bitsPerPixel = 18;
			break;
		case PIPE_DDI_12BPC:
			bitsPerPixel = 36;
			break;
		default:
			ERROR("%s: DP illegal link colordepth set.\n", __func__);
			return B_ERROR;
	}
	TRACE("%s: DP link colordepth: %" B_PRIu32 "\n", __func__, bitsPerPixel);

	if (lanes > 4) {
		ERROR("%s: DP illegal number of lanes set.\n", __func__);
		return B_ERROR;
	}
	TRACE("%s: DP mode with %" B_PRIx32 " lane(s) in use\n", __func__, lanes);

	// Reserve 5% for spread-spectrum clock tolerance. Keep the calculation
	// in 64 bits and round up so high pixel clocks cannot wrap the 32-bit
	// intermediate and be accepted with too few lanes.
	uint64 requiredBits = (uint64)timing.pixel_clock * bitsPerPixel * 21;
	requiredBits = (requiredBits + 19) / 20;
	uint64 laneCapacity = (uint64)linkBandwidth * 8;
	uint64 requiredLanes = (requiredBits + laneCapacity - 1) / laneCapacity;
	TRACE("%s: DP mode needs %" B_PRIu64 " lane(s) in use\n", __func__, requiredLanes);
	if (requiredLanes > lanes) {
		//Note that we *must* abort as otherwise the PIPE/DP-link hangs forever (without retraining!).
		ERROR("%s: DP not enough lanes active for requested mode.\n", __func__);
		return B_ERROR;
	}

	//Setup Data M/N
	uint64 linkspeed = lanes * linkBandwidth * 8;
	uint64 ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	uint64 ret_m = timing.pixel_clock * ret_n * bitsPerPixel / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	//Set TU size bits (to default, max) before link training so that error detection works
	write32(INTEL_TRANSCODER_A_DATA_M1 + fPipeOffset, ret_m | INTEL_TRANSCODER_MN_TU_SIZE_MASK);
	write32(INTEL_TRANSCODER_A_DATA_N1 + fPipeOffset, ret_n);

	//Setup Link M/N
	linkspeed = linkBandwidth;
	ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	ret_m = timing.pixel_clock * ret_n / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	write32(INTEL_TRANSCODER_A_LINK_M1 + fPipeOffset, ret_m);
	//Writing Link N triggers all four registers to be activated also (on next VBlank)
	write32(INTEL_TRANSCODER_A_LINK_N1 + fPipeOffset, ret_n);

	TRACE("%s: DP M1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_DATA_M1 + fPipeOffset));
	TRACE("%s: DP N1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_DATA_N1 + fPipeOffset));
	TRACE("%s: DP M1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_LINK_M1 + fPipeOffset));
	TRACE("%s: DP N1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_TRANSCODER_A_LINK_N1 + fPipeOffset));

	return B_OK;
}


status_t
DisplayPort::ValidateDisplayMode(const display_mode& mode) const
{
	status_t status = Port::ValidateDisplayMode(mode);
	if (status != B_OK)
		return status;

	const uint32 generation = gInfo->shared_info->device_type.Generation();
	if (generation <= 4) {
		// The legacy path is fixed at HBR (2.70 Gbit/s), four lanes,
		// RGB 8 bpc. Sink DPCD is checked later by the AUX link setup.
		const uint64 requiredBits = ((uint64)mode.timing.pixel_clock
			* 24 * 21 + 19) / 20;
		const uint64 availableBits = (uint64)4 * 270000 * 8;
		return requiredBits <= availableBits ? B_OK : B_NOT_SUPPORTED;
	}

	// Gen6/7 use the BIOS-programmed source link. Validate the mode against
	// that existing configuration without issuing AUX transactions or
	// changing link state. Sink capability is still checked in modeset.
	if (generation > 7)
		return B_OK;
	if (fPipe == NULL)
		return B_NO_INIT;

	const bool embedded = PortIndex() == INTEL_PORT_A
		&& (gInfo->shared_info->device_type.IsMobile() || _IsEDPPort());
	display_timing hardwareTiming = mode.timing;
	if (embedded && gInfo->shared_info->got_vbt) {
		const display_timing& panelTiming = gInfo->shared_info->panel_timing;
		if (panelTiming.h_display == 0 || panelTiming.v_display == 0
			|| panelTiming.pixel_clock == 0)
			return B_BAD_DATA;
		if (panelTiming.h_display != mode.timing.h_display
			|| panelTiming.v_display != mode.timing.v_display)
			hardwareTiming = panelTiming;
	}
	display_mode hardwareMode = mode;
	hardwareMode.timing = hardwareTiming;
	status = Port::ValidateDisplayMode(hardwareMode);
	if (status != B_OK)
		return status;

	uint32 linkBandwidth = 270000;
	uint32 lanes;
	uint32 bitsPerPixel;
	if (embedded) {
		uint32 portState = read32(_PortRegister());
		switch ((portState & INTEL_DISP_EDP_PLL_FREQ_MASK)
				>> INTEL_DISP_EDP_PLL_FREQ_SHIFT) {
			case INTEL_DISP_EDP_PLL_FREQ_270:
				linkBandwidth = 270000;
				break;
			case INTEL_DISP_EDP_PLL_FREQ_162:
				linkBandwidth = 162000;
				break;
			default:
				return B_BAD_DATA;
		}
		uint32 color = (read32(INTEL_DISPLAY_A_PIPE_CONTROL)
			& INTEL_PIPE_BPC_MASK) >> INTEL_PIPE_COLOR_SHIFT;
		switch (color) {
			case INTEL_PIPE_8BPC: bitsPerPixel = 24; break;
			case INTEL_PIPE_10BPC: bitsPerPixel = 30; break;
			case INTEL_PIPE_6BPC: bitsPerPixel = 18; break;
			case INTEL_PIPE_12BPC: bitsPerPixel = 36; break;
			default: return B_BAD_DATA;
		}
		lanes = ((portState & INTEL_DISP_PORT_WIDTH_MASK)
			>> INTEL_DISP_PORT_WIDTH_SHIFT) + 1;
	} else {
		uint32 pipeOffset = 0;
		switch (fPipe->Index()) {
			case INTEL_PIPE_B: pipeOffset = 0x1000; break;
			case INTEL_PIPE_C: pipeOffset = 0x2000; break;
			default: break;
		}
		uint32 portState = read32(_PortRegister());
		lanes = ((portState & INTEL_DISP_PORT_WIDTH_MASK)
			>> INTEL_DISP_PORT_WIDTH_SHIFT) + 1;
		uint32 color = (read32(INTEL_TRANSCODER_A_DP_CTL + pipeOffset)
			& INTEL_TRANS_DP_BPC_MASK) >> INTEL_TRANS_DP_COLOR_SHIFT;
		switch (color) {
			case PIPE_DDI_8BPC: bitsPerPixel = 24; break;
			case PIPE_DDI_10BPC: bitsPerPixel = 30; break;
			case PIPE_DDI_6BPC: bitsPerPixel = 18; break;
			case PIPE_DDI_12BPC: bitsPerPixel = 36; break;
			default: return B_BAD_DATA;
		}
	}

	if (lanes == 0 || lanes > 4)
		return B_BAD_DATA;
	const uint64 requiredBits = ((uint64)hardwareTiming.pixel_clock
		* bitsPerPixel * 21 + 19) / 20;
	const uint64 availableBits = (uint64)lanes * linkBandwidth * 8;
	return requiredBits <= availableBits ? B_OK : B_NOT_SUPPORTED;
}


status_t
DisplayPort::SetDisplayMode(display_mode* target, uint32 colorMode)
{
	CALLED();
	TRACE("%s: %s %dx%d\n", __func__, PortName(), target->timing.h_display,
		target->timing.v_display);

	if (fPipe == NULL) {
		ERROR("%s: Setting display mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	status_t result = B_OK;
	if (gInfo->shared_info->device_type.Generation() <= 4) {
		result = _SetPortLinkGen4(target->timing);
		if (result == B_OK)
			fPipe->ConfigureTimings(target);
	} else {
		display_timing hardwareTarget = target->timing;
		bool needsScaling = false;
		if ((PortIndex() == INTEL_PORT_A)
			&& (gInfo->shared_info->device_type.IsMobile() || _IsEDPPort())) {
			// For internal panels, we may need to set the timings according to the panel
			// native video mode, and let the panel fitter do the scaling.
			// note: upto/including generation 5 laptop panels are still LVDS types, handled elsewhere.

			if (gInfo->shared_info->got_vbt) {
				// Set vbios hardware panel mode as base
				hardwareTarget = gInfo->shared_info->panel_timing;

				if (hardwareTarget.h_display == target->timing.h_display
						&& hardwareTarget.v_display == target->timing.v_display) {
					// We are feeding the native video mode, nothing to do: disable scaling
					TRACE("%s: Requested mode is panel's native resolution: disabling scaling\n", __func__);
				} else {
					// We need to enable the panel fitter
					TRACE("%s: Requested mode is not panel's native resolution: enabling scaling\n", __func__);
					needsScaling = true;
				}
			} else {
				//fixme: We should now first try for EDID info detailed timing, highest res in list: that's the
				//native mode as well. If we also have no EDID, then fallback to setting mode directly as below.

				TRACE("%s: Setting internal panel mode without VBT info generation, scaling may not work\n",
					__func__);
				// We don't have VBT data, try to set the requested mode directly
				// and hope for the best
				hardwareTarget = target->timing;
			}
		}

		result = B_OK;
		if (PortIndex() != INTEL_PORT_A)
			result = _SetPortLinkGen6(hardwareTarget);

		if (result == B_OK) {
			uint32 lanes = 0;
			uint32 linkBandwidth = 0;
			uint32 bitsPerPixel = 0;
			if (PortIndex() != INTEL_PORT_A) {
				FDILink* link = fPipe->FDI();
				if (link != NULL) {
					result = link->PreTrain(&hardwareTarget, &linkBandwidth,
						&lanes, &bitsPerPixel);
					if (result == B_OK)
						result = fPipe->SetFDILink(hardwareTarget,
							linkBandwidth, lanes, bitsPerPixel);
					if (result == B_OK)
						result = link->Train(&hardwareTarget, lanes);
				}
			} else {
				// 'local' eDP port is in use
				linkBandwidth =
					(read32(INTEL_DISPLAY_PORT_A) & INTEL_DISP_EDP_PLL_FREQ_MASK) >> INTEL_DISP_EDP_PLL_FREQ_SHIFT;
				switch (linkBandwidth) {
					case INTEL_DISP_EDP_PLL_FREQ_270:
						linkBandwidth = 270000; //khz
						break;
					case INTEL_DISP_EDP_PLL_FREQ_162:
						linkBandwidth = 162000; //khz
						break;
					default:
						ERROR("%s: eDP has an invalid link reference clock ID\n",
							__func__);
						result = B_BAD_DATA;
				}

				bitsPerPixel =
					(read32(INTEL_DISPLAY_A_PIPE_CONTROL) & INTEL_PIPE_BPC_MASK) >> INTEL_PIPE_COLOR_SHIFT;
				switch (bitsPerPixel) {
					case INTEL_PIPE_8BPC:
						bitsPerPixel = 24;
						break;
					case INTEL_PIPE_10BPC:
						bitsPerPixel = 30;
						break;
					case INTEL_PIPE_6BPC:
						bitsPerPixel = 18;
						break;
					case INTEL_PIPE_12BPC:
						bitsPerPixel = 36;
						break;
					default:
						bitsPerPixel = 0;
				}

				lanes =
					((read32(INTEL_DISPLAY_PORT_A) & INTEL_DISP_PORT_WIDTH_MASK) >> INTEL_DISP_PORT_WIDTH_SHIFT) + 1;

				// Validate the active eDP link against the panel's DPCD
				// capabilities. Do not infer support from the BIOS setting.
				uint8 requiredLinkRate = linkBandwidth == 270000 ? 0x0a
					: linkBandwidth == 162000 ? 0x06 : 0;
				if (result == B_OK && (requiredLinkRate == 0
					|| lanes == 0 || lanes > 4))
					result = B_BAD_DATA;
				if (result == B_OK)
					result = _ValidateSinkLink(requiredLinkRate, lanes);
				if (result == B_OK)
					result = fPipe->SetFDILink(hardwareTarget, linkBandwidth,
						lanes, bitsPerPixel);
			}

			if (result == B_OK) {
				PanelFitter* fitter = fPipe->PFT();
				if (fitter != NULL)
					fitter->Enable(hardwareTarget);

				// Program general pipe config only after the external link or
				// eDP link parameters have passed validation.
				fPipe->Configure(target);

				// Pll programming is not needed for (e)DP.
				fPipe->ConfigureTimings(target, !needsScaling, PortIndex());
			} else {
				ERROR("%s: FDI/DP link setup failed for %s (%" B_PRId32 ")\n",
					__func__, PortName(), result);
			}
		} else {
			TRACE("%s: Setting display mode via fallback: using scaling!\n", __func__);
			// Keep monitor at native mode and scale image to that
			fPipe->ConfigureScalePos(target);
		}
	}

	// Set fCurrentMode to our set display mode
	memcpy(&fCurrentMode, target, sizeof(display_mode));

	return result;
}


// #pragma mark - Embedded DisplayPort


EmbeddedDisplayPort::EmbeddedDisplayPort()
	:
	DisplayPort(INTEL_PORT_A, "Embedded DisplayPort")
{
}


bool
EmbeddedDisplayPort::IsConnected()
{
	addr_t portRegister = _PortRegister();

	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		portRegister);

	if (!gInfo->shared_info->device_type.IsMobile()) {
		TRACE("%s: skipping eDP on non-mobile GPU\n", __func__);
		return false;
	}

	if ((read32(portRegister) & DISPLAY_MONITOR_PORT_DETECTED) == 0) {
		TRACE("%s: %s link not detected\n", __func__, PortName());
		return false;
	}

	HasEDID();

	// If eDP has EDID, awesome. We use it.
	// No EDID? The modesetting code falls back to VBIOS panel_mode
	return true;
}


// #pragma mark - Digital Display Port


DigitalDisplayInterface::DigitalDisplayInterface(port_index index,
		const char* baseName)
	:
	Port(index, baseName)
{
	// As of Haswell, Intel decided to change eDP ports to a "DDI" bus...
	// on a dare because the hardware engineers were drunk one night.
}


addr_t
DigitalDisplayInterface::_PortRegister()
{
	// TODO: Linux does a DDI_BUF_CTL(INTEL_PORT_A) which is cleaner
	// (but we have to ensure the offsets + region base is correct)
	switch (PortIndex()) {
		case INTEL_PORT_A:
			return DDI_BUF_CTL_A;
		case INTEL_PORT_B:
			return DDI_BUF_CTL_B;
		case INTEL_PORT_C:
			return DDI_BUF_CTL_C;
		case INTEL_PORT_D:
			return DDI_BUF_CTL_D;
		case INTEL_PORT_E:
			return DDI_BUF_CTL_E;
		case INTEL_PORT_F:
			if ((gInfo->shared_info->device_type.Generation() > 8) &&
				!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_SKY))
				return DDI_BUF_CTL_F;
			return 0;
		case INTEL_PORT_G:
			if (gInfo->shared_info->device_type.Generation() >= 12)
				return DDI_BUF_CTL_G;
			return 0;
		default:
			return 0;
	}
	return 0;
}


addr_t
DigitalDisplayInterface::_DDCRegister()
{
	return Port::_DDCPin();
}


status_t
DigitalDisplayInterface::Power(bool enabled)
{
	if (fPipe == NULL) {
		ERROR("%s: Setting power without assigned pipe!\n", __func__);
		return B_ERROR;
	}
	TRACE("%s: %s DDI enabled: %s\n", __func__, PortName(),
		enabled ? "true" : "false");

	fPipe->Enable(enabled);

	//nogo currently.. (kills output forever)
#if 0
	addr_t portRegister = _PortRegister();
	uint32 state = read32(portRegister);
	write32(portRegister,
		enabled ? (state | DDI_BUF_CTL_ENABLE) : (state & ~DDI_BUF_CTL_ENABLE));
	read32(portRegister);
#endif

	return B_OK;
}


static addr_t
haswell_port_clock_register(port_index port)
{
	switch (port) {
		case INTEL_PORT_A:
			return PORT_CLK_SEL_A;
		case INTEL_PORT_B:
			return PORT_CLK_SEL_B;
		case INTEL_PORT_C:
			return PORT_CLK_SEL_C;
		case INTEL_PORT_D:
			return PORT_CLK_SEL_D;
		case INTEL_PORT_E:
			return PORT_CLK_SEL_E;
		default:
			return 0;
	}
}


static bool
haswell_port_link_clock_khz(port_index port, uint32* _linkClockKHz)
{
	addr_t registerAddress = haswell_port_clock_register(port);
	if (registerAddress == 0 || _linkClockKHz == NULL)
		return false;

	uint32 selection = read32(registerAddress);
	return haswell_ddi_link_clock_khz(selection, read32(LCPLL_CTL),
		read32(INTEL_SPLL_CTL), read32(INTEL_WRPLL_CTL_1_DPLL2),
		read32(INTEL_WRPLL_CTL_2_DPLL3), _linkClockKHz);
}



static status_t
haswell_prepare_ddi_translations(port_index port)
{
	const haswell_ddi_translation* entries = NULL;
	size_t count = 0;
	if (!haswell_ddi_get_translation_table((uint32)port, &entries, &count)
		|| entries == NULL || count != 9)
		return B_NOT_SUPPORTED;

	addr_t bufferRegister = 0;
	switch (port) {
		case INTEL_PORT_A: bufferRegister = DDI_BUF_CTL_A; break;
		case INTEL_PORT_B: bufferRegister = DDI_BUF_CTL_B; break;
		case INTEL_PORT_C: bufferRegister = DDI_BUF_CTL_C; break;
		case INTEL_PORT_D: bufferRegister = DDI_BUF_CTL_D; break;
		case INTEL_PORT_E: bufferRegister = DDI_BUF_CTL_E; break;
		default: return B_NOT_SUPPORTED;
	}

	// Never rewrite PHY translation registers under an enabled DDI buffer.
	// If firmware left the buffer active, require its table to match the
	// Haswell DP/eDP or FDI table before adopting the port.
	bool bufferEnabled = (read32(bufferRegister) & DDI_BUF_CTL_ENABLE) != 0;
	for (uint32 i = 0; i < count; i++) {
		uint32 lowOffset, highOffset;
		if (!haswell_ddi_translation_register_offset((uint32)port, i,
				false, &lowOffset)
			|| !haswell_ddi_translation_register_offset((uint32)port, i,
					true, &highOffset))
			return B_BAD_DATA;

		addr_t lowRegister = lowOffset | REGS_NORTH_PIPE_AND_PORT;
		addr_t highRegister = highOffset | REGS_NORTH_PIPE_AND_PORT;
		if (bufferEnabled) {
			if (read32(lowRegister) != entries[i].low
				|| read32(highRegister) != entries[i].high) {
				ERROR("%s: active Haswell DDI %d translation entry %"
					B_PRIu32 " differs from required table\n",
					__func__, port, i);
				return B_NOT_SUPPORTED;
			}
		} else {
			write32(lowRegister, entries[i].low);
			write32(highRegister, entries[i].high);
			if (read32(lowRegister) != entries[i].low
				|| read32(highRegister) != entries[i].high) {
				ERROR("%s: Haswell DDI %d translation readback failed "
					"at entry %" B_PRIu32 "\n", __func__, port, i);
				return B_ERROR;
			}
		}
	}
	return B_OK;
}

static bool
haswell_port_clock_is_ready(port_index port)
{
	uint32 linkClockKHz;
	return haswell_port_link_clock_khz(port, &linkClockKHz);
}


status_t
DigitalDisplayInterface::SetPipe(Pipe* pipe)
{
	CALLED();

	if (pipe == NULL)
		return B_BAD_VALUE;

	if (fPipe != NULL) {
		if (fPipe == pipe)
			return B_OK;
		ERROR("%s: Cannot reassign an already-owned DDI pipe\n", __PRETTY_FUNCTION__);
		return B_BUSY;
	}

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		// Haswell has three fixed pipe/transcoder pairs (A/A, B/B, C/C)
		// plus a shared eDP transcoder which can take any one pipe.
		// Transcoders A/B/C can each select DDI B/C/D/E.
		addr_t functionRegister = 0;
		uint32 routeMask = PIPE_DDI_SELECT_MASK;
		uint32 routeValue = 0;
		bool edp = PortIndex() == INTEL_PORT_A;

		uint32 pipeOffset;
		switch (pipe->Index()) {
			case INTEL_PIPE_A:
				pipeOffset = 0;
				break;
			case INTEL_PIPE_B:
				pipeOffset = 0x1000;
				break;
			case INTEL_PIPE_C:
				pipeOffset = 0x2000;
				break;
			default:
				ERROR("%s: Haswell DDI cannot route pipe %d\n", __func__,
					pipe->Index());
				return B_NOT_SUPPORTED;
		}

		if (!haswell_port_clock_is_ready(PortIndex())) {
			ERROR("%s: Haswell DDI %d has no enabled port clock source\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}

		status_t translationStatus = haswell_prepare_ddi_translations(PortIndex());
		if (translationStatus != B_OK)
			return translationStatus;

		if (edp) {
			functionRegister = PIPE_DDI_FUNC_CTL_EDP;
			routeMask = PIPE_DDI_EDP_INPUT_MASK;
			switch (pipe->Index()) {
				case INTEL_PIPE_A:
					routeValue = PIPE_DDI_EDP_INPUT_A_ONOFF;
					break;
				case INTEL_PIPE_B:
					routeValue = PIPE_DDI_EDP_INPUT_B_ONOFF;
					break;
				case INTEL_PIPE_C:
					routeValue = PIPE_DDI_EDP_INPUT_C_ONOFF;
					break;
			}
		} else {
			functionRegister = PIPE_DDI_FUNC_CTL_A + pipeOffset;
			switch (PortIndex()) {
				case INTEL_PORT_B:
					routeValue = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_B);
					break;
				case INTEL_PORT_C:
					routeValue = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_C);
					break;
				case INTEL_PORT_D:
					routeValue = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_D);
					break;
				case INTEL_PORT_E:
					routeValue = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_E);
					break;
				default:
					ERROR("%s: Haswell DDI port %d has no supported transcoder route\n",
						__func__, PortIndex());
					return B_NOT_SUPPORTED;
			}
		}

		uint32 function = read32(functionRegister);
		bool routeMatches = (function & routeMask) == routeValue;
		// Both A_ON and A_ONOFF select Pipe A for the eDP transcoder.
		if (edp && pipe->Index() == INTEL_PIPE_A
			&& (function & routeMask) == PIPE_DDI_EDP_INPUT_A_ON)
			routeMatches = true;
		if (!edp) {
			// MST is not implemented by this accelerant. Refuse an ambiguous
			// multi-transcoder assignment to one DDI port.
			for (uint32 otherOffset = 0; otherOffset <= 0x2000;
					otherOffset += 0x1000) {
				addr_t otherRegister = PIPE_DDI_FUNC_CTL_A + otherOffset;
				if (otherRegister == functionRegister)
					continue;
				uint32 other = read32(otherRegister);
				if ((other & PIPE_DDI_FUNC_CTL_ENABLE) != 0
					&& (other & routeMask) == routeValue) {
					ERROR("%s: DDI %d is already active on another transcoder\n",
						__func__, PortIndex());
					return B_BUSY;
				}
			}
		}
		if ((function & PIPE_DDI_FUNC_CTL_ENABLE) != 0 && !routeMatches) {
				ERROR("%s: DDI %d is active on a different transcoder route\n",
					__func__, PortIndex());
				return B_BUSY;
		}

		if (!routeMatches) {
			if (pipe->IsEnabled()) {
				ERROR("%s: Refusing to reroute enabled pipe %d\n", __func__,
					pipe->Index());
				return B_BUSY;
			}

			write32(functionRegister, (function & ~routeMask) | routeValue);
			uint32 readback = read32(functionRegister);
			if ((readback & routeMask) != routeValue) {
				ERROR("%s: DDI route readback failed (register 0x%" B_PRIxADDR
					", value 0x%" B_PRIx32 ")\n", __func__, functionRegister,
					readback);
				return B_ERROR;
			}
		}

		// The transcoder clock must select the same DDI port clock. Haswell
		// eDP is a special always-on path and has no programmable A/B/C
		// TRANS_CLK_SEL route.
		if (!edp) {
			addr_t transcoderClockRegister;
			switch (pipe->Index()) {
				case INTEL_PIPE_A:
					transcoderClockRegister = TRANS_CLK_SEL_A;
					break;
				case INTEL_PIPE_B:
					transcoderClockRegister = TRANS_CLK_SEL_B;
					break;
				case INTEL_PIPE_C:
					transcoderClockRegister = TRANS_CLK_SEL_C;
					break;
				default:
					return B_NOT_SUPPORTED;
			}
			uint32 expectedClock = TRANS_CLK_SEL_PORT(
				(uint32)PortIndex() - (uint32)INTEL_PORT_A);
			uint32 clockState = read32(transcoderClockRegister);
			if ((clockState & TRANS_CLK_SEL_MASK) != expectedClock) {
				if ((function & PIPE_DDI_FUNC_CTL_ENABLE) != 0
					|| pipe->IsEnabled()) {
					ERROR("%s: Refusing to reroute active transcoder clock for pipe %d\n",
						__func__, pipe->Index());
					return B_BUSY;
				}
				write32(transcoderClockRegister,
					(clockState & ~TRANS_CLK_SEL_MASK) | expectedClock);
				uint32 readback = read32(transcoderClockRegister);
				if ((readback & TRANS_CLK_SEL_MASK) != expectedClock) {
					ERROR("%s: Haswell transcoder clock route readback failed\n",
						__func__);
					return B_ERROR;
				}
			}
		}
	}

	fPipe = pipe;

	// Disable the primary plane until modesetting enables the new route.
	if (fPipe->IsEnabled())
		fPipe->Enable(false);

	return B_OK;
}


status_t
DigitalDisplayInterface::SetupI2c(i2c_bus *bus)
{
	CALLED();

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0) {
		if (!_IsDisplayPortInVBT())
			return Port::SetupI2c(bus);
	}

	return _SetupDpAuxI2c(bus);
}


status_t
DigitalDisplayInterface::SetupI2cFallback(i2c_bus *bus)
{
	CALLED();

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0
		&& _IsDisplayPortInVBT() && _IsHdmiInVBT()) {
		return Port::SetupI2c(bus);
	}

	return B_ERROR;
}


bool
DigitalDisplayInterface::IsConnected()
{
	addr_t portRegister = _PortRegister();

	TRACE("%s: %s PortRegister: 0x%" B_PRIxADDR "\n", __func__, PortName(),
		portRegister);

	// Please note: Skylake and up (Desktop) might use eDP for a seperate active VGA converter chip.
	if (portRegister == 0) {
		TRACE("%s: Port not implemented\n", __func__);
		return false;
	}

	// newer chipsets support 4 lanes on all ports
	fMaxLanes = 4;
	if ((gInfo->shared_info->device_type.Generation() < 9) ||
		gInfo->shared_info->device_type.InGroup(INTEL_GROUP_SKY)) {
		// Probe a little port info.
		if ((read32(DDI_BUF_CTL_A) & DDI_A_4_LANES) != 0) {
			switch (PortIndex()) {
				case INTEL_PORT_A:
					fMaxLanes = 4;
					break;
				case INTEL_PORT_E:
					fMaxLanes = 0;
					break;
				default:
					fMaxLanes = 4;
					break;
			}
		} else {
			switch (PortIndex()) {
				case INTEL_PORT_A:
					fMaxLanes = 2;
					break;
				case INTEL_PORT_E:
					fMaxLanes = 2;
					break;
				default:
					fMaxLanes = 4;
					break;
			}
		}
	}

	const uint32 deviceConfigCount = gInfo->shared_info->device_config_count;
	if (gInfo->shared_info->device_type.Generation() >= 6 && deviceConfigCount > 0) {
		// check VBT mapping
		if (!_IsPortInVBT()) {
			TRACE("%s: %s: port not found in VBT\n", __func__, PortName());
			return false;
		} else
			TRACE("%s: %s: port found in VBT\n", __func__, PortName());
	}

	TRACE("%s: %s Maximum Lanes: %" B_PRId8 "\n", __func__,
		PortName(), fMaxLanes);

	// fetch EDID but determine 'in use' later (below) so we also catch screens that fail EDID
	bool edidDetected = HasEDID();

	// On laptops we always have an internal panel.. (on the eDP port on DDI systems, fixed on eDP pipe)
	uint32 pipeState = 0;
	if ((gInfo->shared_info->device_type.IsMobile() || _IsEDPPort())
		&& (PortIndex() == INTEL_PORT_A)) {
		if (gInfo->shared_info->device_type.Generation() < 12) {
			// TODO: the pipe state isn't reliable after gen11
			pipeState = read32(PIPE_DDI_FUNC_CTL_EDP);
			TRACE("%s: PIPE_DDI_FUNC_CTL_EDP: 0x%" B_PRIx32 "\n", __func__, pipeState);
			if (!(pipeState & PIPE_DDI_FUNC_CTL_ENABLE)) {
				TRACE("%s: Laptop, but eDP port down\n", __func__);
				return false;
			}
		}
		if (edidDetected)
			return true;
		else if (gInfo->shared_info->has_vesa_edid_info) {
			TRACE("%s: Laptop. Using VESA edid info\n", __func__);
			memcpy(&fEDIDInfo, &gInfo->shared_info->vesa_edid_info,	sizeof(edid1_info));
			if (fEDIDState != B_OK) {
				fEDIDState = B_OK;
				// HasEDID now true
				edid_dump(&fEDIDInfo);
			}
			return true;
		} else if (gInfo->shared_info->got_vbt) {
			TRACE("%s: Laptop. No VESA EDID, but force enabled as we have a VBT\n", __func__);
			return true;
		}
		//should not happen:
		TRACE("%s: No (panel) type info found, assuming not connected\n", __func__);
		return false;
	}

	// scan all our non-eDP pipes to find the one connected to the current port and check it's enabled
	for (uint32 pipeCnt = 0; pipeCnt < 3; pipeCnt++) {
		switch (pipeCnt) {
			case 1:
				pipeState = read32(PIPE_DDI_FUNC_CTL_B);
				break;
			case 2:
				pipeState = read32(PIPE_DDI_FUNC_CTL_C);
				break;
			default:
				pipeState = read32(PIPE_DDI_FUNC_CTL_A);
				break;
		}
		if ((((pipeState & PIPE_DDI_SELECT_MASK) >> PIPE_DDI_SELECT_SHIFT) + 1) == (uint32)PortIndex()) {
			TRACE("%s: PIPE_DDI_FUNC_CTL nr %" B_PRIx32 ": 0x%" B_PRIx32 "\n", __func__, pipeCnt + 1, pipeState);
			// See if the BIOS enabled our output as it indicates it's in use
			if (pipeState & PIPE_DDI_FUNC_CTL_ENABLE) {
				TRACE("%s: Connected\n", __func__);
				return true;
			}
		}
	}

	// A successful EDID read proves that a sink is attached. Do not make
	// physical connection detection depend on whether an unrelated pipe is
	// currently enabled: a connected monitor may be powered down or not yet
	// assigned to a transcoder.
	if (edidDetected) {
		TRACE("%s: EDID sink detected\n", __func__);
		return true;
	}

	TRACE("%s: Not connected\n", __func__);
	return false;
}

status_t
DigitalDisplayInterface::_SetPortLinkGen8(const display_timing& timing, uint32 pllSel)
{
	//fixme: always so on pre gen 9?
	uint32 linkBandwidth = 270000; // kHz

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		// Read the actual per-port source and its PLL dividers. The former
		// fixed-HBR fallback could incorrectly approve a mode on an RBR or
		// HBR2 link, or program M/N against a clock that was not selected.
		if (!haswell_port_link_clock_khz(PortIndex(), &linkBandwidth)) {
			ERROR("%s: Haswell DDI %d has an invalid or disabled link clock\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}
	} else if (gInfo->shared_info->device_type.Generation() >= 11) {
		ERROR("%s: DDI PLL selection not implemented for Gen11, "
			"assuming default DP-link reference\n", __func__);
	} else if (gInfo->shared_info->device_type.Generation() >= 9) {
		if (pllSel != 0xff) {
			linkBandwidth = (read32(SKL_DPLL_CTRL1) >> (1 + 6 * pllSel)) & SKL_DPLL_DP_LINKRATE_MASK;
			switch (linkBandwidth) {
				case SKL_DPLL_CTRL1_2700:
					linkBandwidth = 2700000 / 5;
					break;
				case SKL_DPLL_CTRL1_1350:
					linkBandwidth = 1350000 / 5;
					break;
				case SKL_DPLL_CTRL1_810:
					linkBandwidth =  810000 / 5;
					break;
				case SKL_DPLL_CTRL1_1620:
					linkBandwidth = 1620000 / 5;
					break;
				case SKL_DPLL_CTRL1_1080:
					linkBandwidth = 1080000 / 5;
					break;
				case SKL_DPLL_CTRL1_2160:
					linkBandwidth = 2160000 / 5;
					break;
				default:
					linkBandwidth = 270000;
					ERROR("%s: DDI No known DP-link reference clock selected, assuming default\n", __func__);
					break;
			}
		} else {
			ERROR("%s: DDI No known PLL selected, assuming default DP-link reference\n", __func__);
		}
	}
	TRACE("%s: DDI DP-link reference clock is %gMhz\n", __func__, linkBandwidth / 1000.0f);

	uint32 fPipeOffset = 0;
	switch (fPipe->Index()) {
		case INTEL_PIPE_B:
			fPipeOffset = 0x1000;
			break;
		case INTEL_PIPE_C:
			fPipeOffset = 0x2000;
			break;
		case INTEL_PIPE_D:
			return B_NOT_SUPPORTED;
		default:
			break;
	}

	// DDI A is driven by the dedicated eDP transcoder, regardless of which
	// display pipe feeds it. Its M/N and function-control registers therefore
	// use the EDP transcoder offset, not the selected pipe's offset.
	if (PortIndex() == INTEL_PORT_A)
		fPipeOffset = 0xf000;

	TRACE("%s: DDI M1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_DATA_M + fPipeOffset));
	TRACE("%s: DDI N1 data before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_DATA_N + fPipeOffset));
	TRACE("%s: DDI M1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_LINK_M + fPipeOffset));
	TRACE("%s: DDI N1 link before: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_LINK_N + fPipeOffset));

	uint32 pipeFunc = read32(PIPE_DDI_FUNC_CTL_A + fPipeOffset);
	uint32 bitsPerPixel = (pipeFunc & PIPE_DDI_BPC_MASK) >> PIPE_DDI_COLOR_SHIFT;
	switch (bitsPerPixel) {
		case PIPE_DDI_8BPC:
			bitsPerPixel = 24;
			break;
		case PIPE_DDI_10BPC:
			bitsPerPixel = 30;
			break;
		case PIPE_DDI_6BPC:
			bitsPerPixel = 18;
			break;
		case PIPE_DDI_12BPC:
			bitsPerPixel = 36;
			break;
		default:
			ERROR("%s: DDI illegal link colordepth set.\n", __func__);
			return B_ERROR;
	}
	TRACE("%s: DDI Link Colordepth: %" B_PRIu32 "\n", __func__, bitsPerPixel);

	uint32 lanes = 4;
	uint32 mode = (pipeFunc & PIPE_DDI_MODESEL_MASK) >> PIPE_DDI_MODESEL_SHIFT;
	bool isDisplayPort = mode >= PIPE_DDI_MODE_DP_SST;
	// Only DP modes support fewer than four lanes: read the active config.
	if (isDisplayPort) {
		// On gen 9.5 IceLake 3x mode exists (DSI only), earlier models: reserved value.
		lanes = ((pipeFunc & PIPE_DDI_DP_WIDTH_MASK) >> PIPE_DDI_DP_WIDTH_SHIFT) + 1;
		TRACE("%s: DDI in DP mode with %" B_PRIx32 " lane(s) in use\n", __func__, lanes);
	} else {
		TRACE("%s: DDI in non-DP mode with %" B_PRIx32 " lane(s) in use\n", __func__, lanes);
	}

	// Haswell's DDI link M/N registers cannot make an over-subscribed DP
	// stream fit on the physical link. Reject it before programming any M/N
	// values. Keep this check Haswell-specific: later generations have
	// additional link modes and lane encodings.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
		&& isDisplayPort
		&& !haswell_ddi_dp_bandwidth_is_valid(timing.pixel_clock,
			bitsPerPixel, lanes, linkBandwidth)) {
		ERROR("%s: Haswell DP mode exceeds configured link capacity "
			"(clock %" B_PRIu32 " kHz, %" B_PRIu32 " bpp, %" B_PRIu32
			" lanes, %" B_PRIu32 " kHz link)\n", __func__,
			timing.pixel_clock, bitsPerPixel, lanes, linkBandwidth);
		return B_NOT_SUPPORTED;
	}

	//Setup Data M/N
	uint64 linkspeed = lanes * linkBandwidth * 8;
	uint64 ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	uint64 ret_m = timing.pixel_clock * ret_n * bitsPerPixel / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	//Set TU size bits (to default, max) before link training so that error detection works
	write32(INTEL_DDI_PIPE_A_DATA_M + fPipeOffset, ret_m | FDI_PIPE_MN_TU_SIZE_MASK);
	write32(INTEL_DDI_PIPE_A_DATA_N + fPipeOffset, ret_n);

	//Setup Link M/N
	linkspeed = linkBandwidth;
	ret_n = 1;
	while(ret_n < linkspeed) {
		ret_n *= 2;
	}
	if (ret_n > 0x800000) {
		ret_n = 0x800000;
	}
	ret_m = timing.pixel_clock * ret_n / linkspeed;
	while ((ret_n > 0xffffff) || (ret_m > 0xffffff)) {
		ret_m >>= 1;
		ret_n >>= 1;
	}
	write32(INTEL_DDI_PIPE_A_LINK_M + fPipeOffset, ret_m);
	//Writing Link N triggers all four registers to be activated also (on next VBlank)
	write32(INTEL_DDI_PIPE_A_LINK_N + fPipeOffset, ret_n);

	TRACE("%s: DDI M1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_DATA_M + fPipeOffset));
	TRACE("%s: DDI N1 data after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_DATA_N + fPipeOffset));
	TRACE("%s: DDI M1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_LINK_M + fPipeOffset));
	TRACE("%s: DDI N1 link after: 0x%" B_PRIx32 "\n", __func__, read32(INTEL_DDI_PIPE_A_LINK_N + fPipeOffset));

	return B_OK;
}

status_t
DigitalDisplayInterface::SetDisplayMode(display_mode* target, uint32 colorMode)
{
	CALLED();
	if (target == NULL) {
		ERROR("%s: Invalid display mode pointer for %s\n", __func__, PortName());
		return B_BAD_VALUE;
	}
	TRACE("%s: %s %dx%d\n", __func__, PortName(), target->timing.h_display,
		target->timing.v_display);

	if (fPipe == NULL) {
		ERROR("%s: Setting display mode without assigned pipe!\n", __func__);
		return B_ERROR;
	}

	// Verify that the selected Haswell transcoder still points at this port.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		addr_t functionRegister = PortIndex() == INTEL_PORT_A
			? PIPE_DDI_FUNC_CTL_EDP : PIPE_DDI_FUNC_CTL_A;
		if (PortIndex() != INTEL_PORT_A) {
			switch (fPipe->Index()) {
				case INTEL_PIPE_B:
					functionRegister += 0x1000;
					break;
				case INTEL_PIPE_C:
					functionRegister += 0x2000;
					break;
				case INTEL_PIPE_A:
					break;
				default:
					return B_NOT_SUPPORTED;
			}
		}
		uint32 function = read32(functionRegister);
		uint32 ddiMode = (function & PIPE_DDI_MODESEL_MASK)
			>> PIPE_DDI_MODESEL_SHIFT;
		// This accelerant has no DisplayPort MST payload allocation or VC
		// scheduling. Do not treat an MST transcoder as an SST link: the M/N
		// programming below is only valid for a single-stream transport.
		if (ddiMode == PIPE_DDI_MODE_DP_MST) {
			ERROR("%s: Haswell DDI MST is not supported on port %d\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}

		if (ddiMode == PIPE_DDI_MODE_DP_SST) {
			// Native DPCD capabilities are authoritative for the receiver.
			// Do not trust a BIOS-programmed source link that exceeds the
			// sink's advertised rate or lane count.
			uint8 dpcd[3];
			status_t dpcdStatus = _ReadDpcd(0, dpcd, sizeof(dpcd));
			haswell_dpcd_capabilities sink;
			if (dpcdStatus != B_OK
				|| !haswell_dpcd_parse_capabilities(dpcd, sizeof(dpcd), &sink)) {
				ERROR("%s: Could not read valid DPCD receiver capabilities on port %d\n",
					__func__, PortIndex());
				return B_NOT_SUPPORTED;
			}

			uint32 sourceLinkClock;
			if (!haswell_port_link_clock_khz(PortIndex(), &sourceLinkClock))
				return B_NOT_SUPPORTED;
			uint32 sinkMaxLinkClock = sink.maxLinkRate
				== HASWELL_DPCD_LINK_RATE_HBR2 ? 540000
				: sink.maxLinkRate == HASWELL_DPCD_LINK_RATE_HBR ? 270000
				: 162000;
			uint32 sourceLanes = ((function & PIPE_DDI_DP_WIDTH_MASK)
				>> PIPE_DDI_DP_WIDTH_SHIFT) + 1;
			if (sourceLinkClock > sinkMaxLinkClock
				|| sourceLanes > sink.maxLaneCount) {
				ERROR("%s: Source link exceeds sink DPCD capabilities "
					"(source %" B_PRIu32 " kHz/%" B_PRIu32 " lanes, "
					"sink %" B_PRIu32 " kHz/%" B_PRIu32 " lanes)\n",
					__func__, sourceLinkClock, sourceLanes, sinkMaxLinkClock,
					sink.maxLaneCount);
				return B_NOT_SUPPORTED;
			}
		}
		uint32 expectedRoute = 0;
		uint32 routeMask = PIPE_DDI_SELECT_MASK;
		if (PortIndex() == INTEL_PORT_A) {
			routeMask = PIPE_DDI_EDP_INPUT_MASK;
			switch (fPipe->Index()) {
				case INTEL_PIPE_A:
					expectedRoute = PIPE_DDI_EDP_INPUT_A_ONOFF;
					break;
				case INTEL_PIPE_B:
					expectedRoute = PIPE_DDI_EDP_INPUT_B_ONOFF;
					break;
				case INTEL_PIPE_C:
					expectedRoute = PIPE_DDI_EDP_INPUT_C_ONOFF;
					break;
				default:
					return B_NOT_SUPPORTED;
			}
		} else {
			switch (PortIndex()) {
				case INTEL_PORT_B:
					expectedRoute = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_B);
					break;
				case INTEL_PORT_C:
					expectedRoute = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_C);
					break;
				case INTEL_PORT_D:
					expectedRoute = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_D);
					break;
				case INTEL_PORT_E:
					expectedRoute = PIPE_DDI_SELECT_PORT(PIPE_DDI_PORT_E);
					break;
				default:
					return B_NOT_SUPPORTED;
			}
		}
		bool routeMatches = (function & routeMask) == expectedRoute;
		if (PortIndex() == INTEL_PORT_A && fPipe->Index() == INTEL_PIPE_A
			&& (function & routeMask) == PIPE_DDI_EDP_INPUT_A_ON)
			routeMatches = true;
		if (!routeMatches) {
			ERROR("%s: Haswell transcoder route changed during modeset\n", __func__);
			return B_BAD_DATA;
		}
		if ((function & PIPE_DDI_FUNC_CTL_ENABLE) == 0) {
			ERROR("%s: Haswell transcoder function is not enabled for port %d\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}
		if (!haswell_port_clock_is_ready(PortIndex())) {
			ERROR("%s: Haswell DDI %d port clock is not ready\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}
		if (PortIndex() != INTEL_PORT_A) {
			addr_t transcoderClockRegister;
			switch (fPipe->Index()) {
				case INTEL_PIPE_A:
					transcoderClockRegister = TRANS_CLK_SEL_A;
					break;
				case INTEL_PIPE_B:
					transcoderClockRegister = TRANS_CLK_SEL_B;
					break;
				case INTEL_PIPE_C:
					transcoderClockRegister = TRANS_CLK_SEL_C;
					break;
				default:
					return B_NOT_SUPPORTED;
			}
			uint32 expectedClock = TRANS_CLK_SEL_PORT(
				(uint32)PortIndex() - (uint32)INTEL_PORT_A);
			if ((read32(transcoderClockRegister) & TRANS_CLK_SEL_MASK)
				!= expectedClock) {
				ERROR("%s: Haswell transcoder clock is routed to another port\n",
					__func__);
				return B_BAD_DATA;
			}
		}
		addr_t portRegister = _PortRegister();
		if (portRegister == 0)
			return B_BAD_DATA;
		if ((read32(portRegister) & DDI_BUF_CTL_ENABLE) == 0) {
			ERROR("%s: Haswell DDI buffer is not enabled for port %d\n",
				__func__, PortIndex());
			return B_NOT_SUPPORTED;
		}
	}


	display_timing hardwareTarget = target->timing;
	bool needsScaling = false;
	if ((PortIndex() == INTEL_PORT_A)
		&& (gInfo->shared_info->device_type.IsMobile() || _IsEDPPort())) {
		// For internal panels, we may need to set the timings according to the panel
		// native video mode, and let the panel fitter do the scaling.

		if (gInfo->shared_info->got_vbt || HasEDID()) {
			// Set vbios hardware panel mode as base
			hardwareTarget = gInfo->shared_info->panel_timing;
			if (HasEDID()) {
				// the first detailed timing supposed to be the best supported one
				int i;
				for (i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; ++i) {
					edid1_detailed_monitor *monitor = &fEDIDInfo.detailed_monitor[i];
					if (monitor->monitor_desc_type == EDID1_IS_DETAILED_TIMING)
						break;
				}
				if (i < EDID1_NUM_DETAILED_MONITOR_DESC) {
					TRACE("%s: Using EDID detailed timing %d for the internal panel\n",
						__func__, i);
					const edid1_detailed_timing& timing
						= fEDIDInfo.detailed_monitor[i].data.detailed_timing;
					hardwareTarget.pixel_clock = timing.pixel_clock * 10;
					hardwareTarget.h_display = timing.h_active;
					hardwareTarget.h_sync_start = timing.h_active + timing.h_sync_off;
					hardwareTarget.h_sync_end = hardwareTarget.h_sync_start + timing.h_sync_width;
					hardwareTarget.h_total = timing.h_active + timing.h_blank;
					hardwareTarget.v_display = timing.v_active;
					hardwareTarget.v_sync_start = timing.v_active + timing.v_sync_off;
					hardwareTarget.v_sync_end = hardwareTarget.v_sync_start + timing.v_sync_width;
					hardwareTarget.v_total = timing.v_active + timing.v_blank;
					hardwareTarget.flags = 0;
					if (timing.sync == 3) {
						if (timing.misc & 1)
							hardwareTarget.flags |= B_POSITIVE_HSYNC;
						if (timing.misc & 2)
							hardwareTarget.flags |= B_POSITIVE_VSYNC;
					}
					if (timing.interlaced)
						hardwareTarget.flags |= B_TIMING_INTERLACED;
				}
			}
			if (hardwareTarget.h_display == target->timing.h_display
					&& hardwareTarget.v_display == target->timing.v_display) {
				// We are setting the native video mode, nothing special to do
				// Note: this means refresh and timing might vary according to requested mode.
				hardwareTarget = target->timing;
				TRACE("%s: Setting internal panel to native resolution at %" B_PRIu32 "Hz\n", __func__,
					hardwareTarget.pixel_clock * 1000 / (hardwareTarget.h_total * hardwareTarget.v_total));
			} else {
				// We need to enable the panel fitter
				TRACE("%s: Hardware mode will actually be %dx%d at %" B_PRIu32 "Hz\n", __func__,
					hardwareTarget.h_display, hardwareTarget.v_display,
					hardwareTarget.pixel_clock * 1000 / (hardwareTarget.h_total * hardwareTarget.v_total));

				// FIXME we should also get the refresh frequency from the target
				// mode, and then "sanitize" the resulting mode we made up.
				needsScaling = true;
			}
		} else {
			TRACE("%s: Setting internal panel mode without VBT info generation, scaling may not work\n",
				__func__);
			// We don't have VBT data, try to set the requested mode directly
			// and hope for the best
			hardwareTarget = target->timing;
		}
	}

	// Setup PanelFitter
	PanelFitter* fitter = fPipe->PFT();
	if (fitter != NULL)
		fitter->Enable(hardwareTarget);

	// skip FDI as it never applies to DDI (on gen7 and 8 only for the real analog VGA port)

	// Program general pipe config
	fPipe->Configure(target);

	// TODO create a PLL class that can abstract the details of setting up the clock generation,
	// and instanciate the correct type depending on the card generation
	uint32 pllSel = 0xff; // no PLL selected
	if (gInfo->shared_info->device_type.Generation() <= 8) {
		unsigned int r2_out, n2_out, p_out;
		hsw_ddi_calculate_wrpll(
			hardwareTarget.pixel_clock * 1000 /* in Hz */,
			&r2_out, &n2_out, &p_out);
		// TODO the computed PLL values are not used for anything?
	} else if (gInfo->shared_info->device_type.Generation() <= 11) {
		skl_wrpll_params wrpll_params;
		skl_ddi_calculate_wrpll(
			hardwareTarget.pixel_clock * 1000 /* in Hz */,
			gInfo->shared_info->pll_info.reference_frequency,
			&wrpll_params);
		fPipe->ConfigureClocksSKL(wrpll_params,
			hardwareTarget.pixel_clock,
			PortIndex(),
			&pllSel);
	} else {
		// Tiger Lake
		// See volume 12, page 180, "HDMI Mode Combo PHY Programming"
		int p, q, k;
		float dco;
		uint32 mode = fPipe->TranscoderMode();
		if ((mode == PIPE_DDI_MODE_DVI || mode == PIPE_DDI_MODE_HDMI)
			&& ComputeHdmiDpll(hardwareTarget.pixel_clock, &p, &q, &k, &dco)) {
			TRACE("PLL settings: DCO=%f, P,Q,K=%d,%d,%d\n", dco, p, q, k);
		} else if ((mode == PIPE_DDI_MODE_DP_SST || mode == PIPE_DDI_MODE_DP_MST)
			&& ComputeDisplayPortDpll(hardwareTarget.pixel_clock, &p, &q, &k, &dco)) {
			TRACE("PLL settings: DCO=%f, P,Q,K=%d,%d,%d\n", dco, p, q, k);
		} else {
			ERROR("%s: Could not find a matching PLL setting\n", __func__);
			return B_ERROR;
		}

		// TODO write a proper way to assign PLLs to pipes and ports.
		int chosenPLL = 0;
		if (PortIndex() == 7)
			chosenPLL = 1;
		TRACE("Using DPLL %d for port %d. PLL settings: DCO=%f, P,Q,K=%d,%d,%d\n", chosenPLL,
			PortIndex(), dco, p, q, k);
		ProgramPLL(chosenPLL, p, q, k, dco);

		// Configure DPLL mapping to port then turn on DPLL clock
		uint32 config = read32(TGL_DPCLKA_CFGCR0);
		TRACE("PLL configuration before changes: %" B_PRIx32 "\n", config);
		if (chosenPLL == 0) {
			config |= TGL_DPCLKA_DDIA_CLOCK_OFF;
			config &= TGL_DPCLKA_DDIA_CLOCK_SELECT;
			write32(TGL_DPCLKA_CFGCR0, config);
			config &= ~TGL_DPCLKA_DDIA_CLOCK_OFF;
			write32(TGL_DPCLKA_CFGCR0, config);
		} else {
			config |= TGL_DPCLKA_DDIB_CLOCK_OFF;
			config &= TGL_DPCLKA_DDIB_CLOCK_SELECT;
			config |= 1 << TGL_DPCLKA_DDIB_CLOCK_SELECT_SHIFT;
			write32(TGL_DPCLKA_CFGCR0, config);
			config &= ~TGL_DPCLKA_DDIB_CLOCK_OFF;
			write32(TGL_DPCLKA_CFGCR0, config);
		}
		TRACE("PLL configuration after changes: %" B_PRIx32 "\n", config);
	}


	// Program target display mode. eDP has a dedicated transcoder whose
	// timing registers are not indexed by the input pipe.
	addr_t transcoderOffset = PortIndex() == INTEL_PORT_A ? 0xf000 : 0;
	fPipe->ConfigureTimings(target, !needsScaling, PortIndex(),
		transcoderOffset);

	// The M/N helper validates the active transcoder's color depth and link
	// configuration; do not report success when it rejects transport values.
	status_t linkStatus = _SetPortLinkGen8(hardwareTarget, pllSel);
	if (linkStatus != B_OK) {
		ERROR("%s: Failed to program DDI M/N values for port %d (%" B_PRId32 ")\n",
			__func__, PortIndex(), linkStatus);
		return linkStatus;
	}


	// Set fCurrentMode to our set display mode
	memcpy(&fCurrentMode, target, sizeof(display_mode));

	return B_OK;
}
