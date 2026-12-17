/*
 * Copyright 2006-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 *		Adrien Destugues, pulkomandy@pulkomandy.tk
 */


#include "intel_extreme.h"

#include <unistd.h>
#include <OS.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

#include <boot_item.h>
#include <driver_settings.h>
#include <util/AreaKeeper.h>
#include <util/kernel_cpp.h>

#include <vesa_info.h>

#include "driver.h"
#include "power.h"
#include "intel_vlv_cck_clock.h"
#include "intel_legacy_cdclk.h"
#include "utility.h"


#define TRACE_INTELEXTREME
#ifdef TRACE_INTELEXTREME
#	define TRACE(x...) dprintf("intel_extreme: " x)
#else
#	define TRACE(x) ;
#endif

#define ERROR(x...) dprintf("intel_extreme: " x)
#define CALLED(x...) TRACE("intel_extreme: CALLED %s\n", __PRETTY_FUNCTION__)


static void
init_overlay_registers(overlay_registers* _registers)
{
	user_memset(_registers, 0, B_PAGE_SIZE);

	overlay_registers registers;
	memset(&registers, 0, sizeof(registers));
	registers.contrast_correction = 0x48;
	registers.saturation_cos_correction = 0x9a;
		// this by-passes contrast and saturation correction

	user_memcpy(_registers, &registers, sizeof(overlay_registers));
}


static void
read_settings(bool &hardwareCursor)
{
	hardwareCursor = false;

	void* settings = load_driver_settings("intel_extreme");
	if (settings != NULL) {
		hardwareCursor = get_driver_boolean_parameter(settings,
			"hardware_cursor", true, true);

		unload_driver_settings(settings);
	}
}


static int32
release_vblank_sem(intel_info &info)
{
	int32 count;
	if (get_sem_count(info.shared_info->vblank_sem, &count) == B_OK
		&& count < 0) {
		release_sem_etc(info.shared_info->vblank_sem, -count,
			B_DO_NOT_RESCHEDULE);
		return B_INVOKE_SCHEDULER;
	}

	return B_HANDLED_INTERRUPT;
}


static int32
release_pipe_vblank_sem(intel_info& info, pipe_index pipe)
{
	if (pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return B_HANDLED_INTERRUPT;

	sem_id sem = info.shared_info->haswell_pipe_vblank_sem[pipe - INTEL_PIPE_A];
	if (sem < B_OK)
		return B_HANDLED_INTERRUPT;

	int32 count;
	if (get_sem_count(sem, &count) == B_OK && count < 0) {
		release_sem_etc(sem, -count, B_DO_NOT_RESCHEDULE);
		return B_INVOKE_SCHEDULER;
	}

	return B_HANDLED_INTERRUPT;
}


static int32
release_pipe_and_global_vblank_sem(intel_info& info, pipe_index pipe)
{
	int32 globalStatus = release_vblank_sem(info);
	int32 pipeStatus = release_pipe_vblank_sem(info, pipe);
	return globalStatus == B_INVOKE_SCHEDULER
		|| pipeStatus == B_INVOKE_SCHEDULER
		? B_INVOKE_SCHEDULER : B_HANDLED_INTERRUPT;
}


static void
gen8_enable_interrupts(intel_info& info, pipe_index pipe, bool enable)
{
	ASSERT(pipe != INTEL_PIPE_ANY);
	ASSERT(info.device_type.Generation() >= 12 || pipe != INTEL_PIPE_D);

	const uint32 regMask = PCH_INTERRUPT_PIPE_MASK_BDW(pipe);
	const uint32 regEnabled = PCH_INTERRUPT_PIPE_ENABLED_BDW(pipe);
	const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(pipe);
	const uint32 value = enable ? PCH_INTERRUPT_VBLANK_BDW : 0;
	write32(info, regIdentity, ~0);
	write32(info, regEnabled, value);
	write32(info, regMask, ~value);
}


static uint32
gen11_enable_global_interrupts(intel_info& info, bool enable)
{
	write32(info, GEN11_GFX_MSTR_IRQ, enable ? GEN11_MASTER_IRQ : 0);
	return enable ? 0 : read32(info, GEN11_GFX_MSTR_IRQ);
}


static uint32
gen8_enable_global_interrupts(intel_info& info, bool enable)
{
	write32(info, PCH_MASTER_INT_CTL_BDW, enable ? PCH_MASTER_INT_CTL_GLOBAL_BDW : 0);
	return enable ? 0 : read32(info, PCH_MASTER_INT_CTL_BDW);
}


/*!
	Checks interrupt status with provided master interrupt control register.
	For Gen8 to Gen11.
*/
static int32
gen8_handle_interrupts(intel_info& info, uint32 interrupt)
{
	int32 handled = B_HANDLED_INTERRUPT;
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_A)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_A);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_pipe_and_global_vblank_sem(info, INTEL_PIPE_A);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
			dprintf("gen8_handle_interrupts unhandled interrupt on pipe A\n");
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_A);
	}
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_B)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_B);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_pipe_and_global_vblank_sem(info, INTEL_PIPE_B);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
			dprintf("gen8_handle_interrupts unhandled interrupt on pipe B\n");
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_B);
	}
	if ((interrupt & PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_C)) != 0) {
		const uint32 regIdentity = PCH_INTERRUPT_PIPE_IDENTITY_BDW(INTEL_PIPE_C);
		uint32 identity = read32(info, regIdentity);
		if ((identity & PCH_INTERRUPT_VBLANK_BDW) != 0) {
			handled = release_pipe_and_global_vblank_sem(info, INTEL_PIPE_C);
			write32(info, regIdentity, identity | PCH_INTERRUPT_VBLANK_BDW);
		} else {
			dprintf("gen8_handle_interrupts unhandled interrupt on pipe C\n");
		}
		interrupt &= ~PCH_MASTER_INT_CTL_PIPE_PENDING_BDW(INTEL_PIPE_C);
	}

	if ((interrupt & GEN8_DE_PORT_IRQ) != 0) {
		uint32 iir = read32(info, GEN8_DE_PORT_IIR);
		if (iir != 0) {
			write32(info, GEN8_DE_PORT_IIR, iir);
		}
		interrupt &= ~GEN8_DE_PORT_IRQ;
	}

	if (info.device_type.Generation() >= 11 && (interrupt & GEN11_DE_HPD_IRQ) != 0) {
		dprintf("gen8_handle_interrupts HPD\n");
		uint32 iir = read32(info, GEN11_DE_HPD_IIR);
		if (iir != 0) {
			dprintf("gen8_handle_interrupts HPD_IIR %" B_PRIx32 "\n", iir);
			write32(info, GEN11_DE_HPD_IIR, iir);
		}
		interrupt &= ~GEN11_DE_HPD_IRQ;
	}

	if ((interrupt & GEN8_DE_PCH_IRQ) != 0) {
		dprintf("gen8_handle_interrupts PCH\n");
		uint32 iir = read32(info, SDEIIR);
		if (iir != 0) {
			dprintf("gen8_handle_interrupts PCH_IIR %" B_PRIx32 "\n", iir);
			write32(info, SDEIIR, iir);
			if (info.shared_info->pch_info >= INTEL_PCH_ICP) {
				uint32 ddiHotplug = read32(info, SHOTPLUG_CTL_DDI);
				write32(info, SHOTPLUG_CTL_DDI, ddiHotplug);
				dprintf("gen8_handle_interrupts PCH_IIR ddiHotplug %" B_PRIx32 "\n", ddiHotplug);

				uint32 tcHotplug = read32(info, SHOTPLUG_CTL_TC);
				write32(info, SHOTPLUG_CTL_TC, tcHotplug);
				dprintf("gen8_handle_interrupts PCH_IIR tcHotplug %" B_PRIx32 "\n", tcHotplug);
			}
		}
		interrupt &= ~GEN8_DE_PCH_IRQ;
	}

	interrupt &= ~PCH_MASTER_INT_CTL_GLOBAL_BDW;
	if (interrupt != 0)
		dprintf("gen8_handle_interrupts unhandled %" B_PRIx32 "\n", interrupt);
	return handled;
}



/** Get the appropriate interrupt mask for enabling or testing interrupts on
 * the given pipe.
 *
 * The bits to test or set are different depending on the hardware generation.
 *
 * \param info Intel_extreme driver information
 * \param pipe pipe to use
 * \param enable true to get the mask for enabling the interrupts, false to get
 *               the mask for testing them.
 */
static uint32
intel_get_interrupt_mask(intel_info& info, pipe_index pipe, bool enable)
{
	uint32 mask = 0;
	bool hasPCH = info.pch_info != INTEL_PCH_NONE;

	// Intel changed the PCH register mapping between Sandy Bridge and the
	// later generations (Ivy Bridge and up).
	// The PCH register itself does not exist in pre-PCH platforms, and the
	// previous interrupt register of course also had a different mapping.

	if (pipe == INTEL_PIPE_A) {
		if (info.device_type.InGroup(INTEL_GROUP_SNB)
				|| info.device_type.InGroup(INTEL_GROUP_ILK))
			mask |= PCH_INTERRUPT_VBLANK_PIPEA_SNB;
		else if (hasPCH)
			mask |= PCH_INTERRUPT_VBLANK_PIPEA;
		else
			mask |= INTERRUPT_VBLANK_PIPEA;
	}

	if (pipe == INTEL_PIPE_B) {
		if (info.device_type.InGroup(INTEL_GROUP_SNB)
				|| info.device_type.InGroup(INTEL_GROUP_ILK))
			mask |= PCH_INTERRUPT_VBLANK_PIPEB_SNB;
		else if (hasPCH)
			mask |= PCH_INTERRUPT_VBLANK_PIPEB;
		else
			mask |= INTERRUPT_VBLANK_PIPEB;
	}

	if (pipe == INTEL_PIPE_C) {
		// The third pipe is present on Haswell and later PCH platforms.
		if (hasPCH && info.device_type.Generation() > 6)
			mask |= PCH_INTERRUPT_VBLANK_PIPEC;
	}

	// On SandyBridge, there is an extra "global enable" flag, which must also
	// be set when enabling the interrupts (but not when testing for them).
	if (enable && info.device_type.InFamily(INTEL_FAMILY_SER5))
		mask |= PCH_INTERRUPT_GLOBAL_SNB;

	return mask;
}


static void
intel_enable_interrupts(intel_info& info, pipes which, bool enable)
{
	uint32 finalMask = 0;
	const uint32 pipeAMask = intel_get_interrupt_mask(info, INTEL_PIPE_A, true);
	const uint32 pipeBMask = intel_get_interrupt_mask(info, INTEL_PIPE_B, true);
	if (which.HasPipe(INTEL_PIPE_A))
		finalMask |= pipeAMask;
	if (which.HasPipe(INTEL_PIPE_B))
		finalMask |= pipeBMask;
	if (which.HasPipe(INTEL_PIPE_C))
		finalMask |= intel_get_interrupt_mask(info, INTEL_PIPE_C, true);

	const uint32 value = enable ? finalMask : 0;

	// Clear all the interrupts
	write32(info, find_reg(info, INTEL_INTERRUPT_IDENTITY), ~0);

	// enable interrupts - we only want VBLANK interrupts
	write32(info, find_reg(info, INTEL_INTERRUPT_ENABLED), value);
	write32(info, find_reg(info, INTEL_INTERRUPT_MASK), ~value);
}


static bool
intel_check_interrupt(intel_info& info, pipes& which)
{
	which.ClearPipe(INTEL_PIPE_ANY);
	const uint32 pipeAMask = intel_get_interrupt_mask(info, INTEL_PIPE_A, false);
	const uint32 pipeBMask = intel_get_interrupt_mask(info, INTEL_PIPE_B, false);
	const uint32 pipeCMask = intel_get_interrupt_mask(info, INTEL_PIPE_C, false);
	const uint32 regIdentity = find_reg(info, INTEL_INTERRUPT_IDENTITY);
	const uint32 interrupt = read32(info, regIdentity);
	if ((interrupt & pipeAMask) != 0)
		which.SetPipe(INTEL_PIPE_A);
	if ((interrupt & pipeBMask) != 0)
		which.SetPipe(INTEL_PIPE_B);
	if ((interrupt & pipeCMask) != 0)
		which.SetPipe(INTEL_PIPE_C);
	return which.HasPipe(INTEL_PIPE_ANY);
}


static void
g35_clear_interrupt_status(intel_info& info, pipe_index pipe)
{
	// These registers do not exist on later GPUs.
	if (info.device_type.Generation() > 4)
		return;

	const uint32 value = DISPLAY_PIPE_VBLANK_STATUS | DISPLAY_PIPE_VBLANK_ENABLED;
	switch (pipe) {
		case INTEL_PIPE_A:
			write32(info, INTEL_DISPLAY_A_PIPE_STATUS, value);
			break;
		case INTEL_PIPE_B:
			write32(info, INTEL_DISPLAY_B_PIPE_STATUS, value);
			break;
		default:
			break;
	}
}


static void
intel_clear_pipe_interrupt(intel_info& info, pipe_index pipe)
{
	// On G35/G45, prior to clearing Display Pipe interrupt in IIR
	// the corresponding interrupt status must first be cleared.
	g35_clear_interrupt_status(info, pipe);

	const uint32 regIdentity = find_reg(info, INTEL_INTERRUPT_IDENTITY);
	const uint32 bit = intel_get_interrupt_mask(info, pipe, false);
	const uint32 identity = read32(info, regIdentity);
	write32(info, regIdentity, identity | bit);
}


/*!
	Interrupt routine for Gen8 and Gen9.
	See Gen12 Display Engine: Interrupt Service Routine chapter.
*/
static int32
gen8_interrupt_handler(void* data)
{
	intel_info& info = *(intel_info*)data;

	uint32 interrupt = gen8_enable_global_interrupts(info, false);
	if (interrupt == 0) {
		gen8_enable_global_interrupts(info, true);
		return B_UNHANDLED_INTERRUPT;
	}

	int32 handled = gen8_handle_interrupts(info, interrupt);

	gen8_enable_global_interrupts(info, true);
	return handled;
}


/*!
	Interrupt routine for Gen11.
	See Gen12 Display Engine: Interrupt Service Routine chapter.
*/
static int32
gen11_interrupt_handler(void* data)
{
	intel_info& info = *(intel_info*)data;

	uint32 interrupt = gen11_enable_global_interrupts(info, false);

	if (interrupt == 0) {
		gen11_enable_global_interrupts(info, true);
		return B_UNHANDLED_INTERRUPT;
	}

	int32 handled = B_HANDLED_INTERRUPT;
	if ((interrupt & GEN11_DISPLAY_IRQ) != 0)
		handled = gen8_handle_interrupts(info, read32(info, GEN11_DISPLAY_INT_CTL));

	gen11_enable_global_interrupts(info, true);
	return handled;
}


static int32
intel_interrupt_handler(void* data)
{
	intel_info &info = *(intel_info*)data;

	pipes which;
	bool shouldHandle = intel_check_interrupt(info, which);

	if (!shouldHandle)
		return B_UNHANDLED_INTERRUPT;

	int32 handled = B_HANDLED_INTERRUPT;

	while (shouldHandle) {
		if (which.HasPipe(INTEL_PIPE_A)) {
			handled = release_pipe_and_global_vblank_sem(info, INTEL_PIPE_A);

			intel_clear_pipe_interrupt(info, INTEL_PIPE_A);
		}

		if (which.HasPipe(INTEL_PIPE_B)) {
			handled = release_pipe_and_global_vblank_sem(info, INTEL_PIPE_B);

			intel_clear_pipe_interrupt(info, INTEL_PIPE_B);
		}

		if (which.HasPipe(INTEL_PIPE_C)) {
			handled = release_pipe_and_global_vblank_sem(info,
				INTEL_PIPE_C);
			intel_clear_pipe_interrupt(info, INTEL_PIPE_C);
		}

		shouldHandle = intel_check_interrupt(info, which);
	}

	return handled;
}


static void
init_interrupt_handler(intel_info &info)
{
	for (uint32 i = 0; i < 3; i++)
		info.shared_info->haswell_pipe_vblank_sem[i] = B_BAD_SEM_ID;

	info.shared_info->vblank_sem = create_sem(0, "intel extreme vblank");
	if (info.shared_info->vblank_sem < B_OK)
		return;

	status_t status = B_OK;
	for (uint32 i = 0; i < 3; i++) {
		info.shared_info->haswell_pipe_vblank_sem[i] = create_sem(0,
			i == 0 ? "intel Haswell pipe A vblank"
			: i == 1 ? "intel Haswell pipe B vblank"
			: "intel Haswell pipe C vblank");
		if (info.shared_info->haswell_pipe_vblank_sem[i] < B_OK) {
			status = B_NO_MEMORY;
			break;
		}
	}

	// We need to change the owner of the sem to the calling team (usually the
	// app_server), because userland apps cannot acquire kernel semaphores
	thread_id thread = find_thread(NULL);
	thread_info threadInfo;
	if (get_thread_info(thread, &threadInfo) != B_OK
		|| set_sem_owner(info.shared_info->vblank_sem, threadInfo.team)
			!= B_OK) {
		status = B_ERROR;
	}
	for (uint32 i = 0; status == B_OK && i < 3; i++) {
		if (set_sem_owner(info.shared_info->haswell_pipe_vblank_sem[i],
				threadInfo.team) != B_OK) {
			status = B_ERROR;
		}
	}

	// Find the right interrupt vector, using MSIs if available.
	info.irq = 0;
	info.use_msi = false;
	if (info.pci->u.h0.interrupt_pin != 0x00) {
		info.irq = info.pci->u.h0.interrupt_line;
		if (info.irq == 0xff)
			info.irq = 0;
	}
	// MSI is known to work from Gen5
	if (info.device_type.Generation() >= 5
		&& gPCI->get_msi_count(info.pci->bus, info.pci->device, info.pci->function) >= 1) {
		uint32 msiVector = 0;
		if (gPCI->configure_msi(info.pci->bus, info.pci->device,
				info.pci->function, 1, &msiVector) == B_OK
			&& gPCI->enable_msi(info.pci->bus, info.pci->device,
				info.pci->function) == B_OK) {
			TRACE("using message signaled interrupts\n");
			info.irq = msiVector;
			info.use_msi = true;
		}
	}

	if (status == B_OK && info.irq != 0) {
		// we've gotten an interrupt line for us to use

		info.fake_interrupts = false;

		if (info.device_type.Generation() >= 8) {
			interrupt_handler handler = &gen8_interrupt_handler;
			if (info.device_type.Generation() >= 11)
				handler = &gen11_interrupt_handler;
			status = install_io_interrupt_handler(info.irq,
				handler, (void*)&info, 0);
			if (status == B_OK) {
				gen8_enable_interrupts(info, INTEL_PIPE_A, true);
				gen8_enable_interrupts(info, INTEL_PIPE_B, true);
				// Broadwell through Ice Lake expose Pipe C and the Gen8
				// interrupt handler already services its vblank identity.
				// Enable it so per-pipe surface retirement can be confirmed.
				gen8_enable_interrupts(info, INTEL_PIPE_C, true);
				gen8_enable_global_interrupts(info, true);

				if (info.device_type.Generation() >= 11) {
					if (info.shared_info->pch_info >= INTEL_PCH_ICP) {
						read32(info, SDEIIR);
						write32(info, SDEIER, 0xffffffff);
						write32(info, SDEIMR, ~SDE_GMBUS_ICP);
						read32(info, SDEIMR);
					}

					uint32 mask = GEN8_AUX_CHANNEL_A;
					mask |= GEN9_AUX_CHANNEL_B | GEN9_AUX_CHANNEL_C | GEN9_AUX_CHANNEL_D;
					mask |= CNL_AUX_CHANNEL_F;
					mask |= ICL_AUX_CHANNEL_E;
					read32(info, GEN8_DE_PORT_IIR);
					write32(info, GEN8_DE_PORT_IER, mask);
					write32(info, GEN8_DE_PORT_IMR, ~mask);
					read32(info, GEN8_DE_PORT_IMR);

					read32(info, GEN8_DE_MISC_IIR);
					write32(info, GEN8_DE_MISC_IER, GEN8_DE_EDP_PSR);
					write32(info, GEN8_DE_MISC_IMR, ~GEN8_DE_EDP_PSR);
					read32(info, GEN8_DE_MISC_IMR);

					read32(info, GEN11_GU_MISC_IIR);
					write32(info, GEN11_GU_MISC_IER, GEN11_GU_MISC_GSE);
					write32(info, GEN11_GU_MISC_IMR, ~GEN11_GU_MISC_GSE);
					read32(info, GEN11_GU_MISC_IMR);

					read32(info, GEN11_DE_HPD_IIR);
					write32(info, GEN11_DE_HPD_IER,
						GEN11_DE_TC_HOTPLUG_MASK | GEN11_DE_TBT_HOTPLUG_MASK);
					write32(info, GEN11_DE_HPD_IMR, 0xffffffff);
					read32(info, GEN11_DE_HPD_IMR);

					write32(info, GEN11_TC_HOTPLUG_CTL, 0);
					write32(info, GEN11_TBT_HOTPLUG_CTL, 0);

					if (info.shared_info->pch_info >= INTEL_PCH_ICP) {
						if (info.shared_info->pch_info <= INTEL_PCH_ADP)
							write32(info, SHPD_FILTER_CNT, SHPD_FILTER_CNT_500_ADJ);
						read32(info, SDEIMR);
						write32(info, SDEIMR, 0x3f023f07);
						read32(info, SDEIMR);

						uint32 ctl = read32(info, SHOTPLUG_CTL_DDI);
						// we enable everything, should come from the VBT
						ctl |= SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_A)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_B)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_C)
							| SHOTPLUG_CTL_DDI_HPD_ENABLE(HPD_PORT_D);
						write32(info, SHOTPLUG_CTL_DDI, ctl);
						ctl = read32(info, SHOTPLUG_CTL_TC);
						// we enable everything, should come from the VBT
						ctl |= SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC1)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC2)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC3)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC4)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC5)
							| SHOTPLUG_CTL_TC_HPD_ENABLE(HPD_PORT_TC6);
						write32(info, SHOTPLUG_CTL_TC, ctl);
					}

					gen11_enable_global_interrupts(info, true);
				}
			}
		} else {
			status = install_io_interrupt_handler(info.irq,
				&intel_interrupt_handler, (void*)&info, 0);
			if (status == B_OK) {
				g35_clear_interrupt_status(info, INTEL_PIPE_A);
				g35_clear_interrupt_status(info, INTEL_PIPE_B);

				pipes which;
				which.SetPipe(INTEL_PIPE_A);
				which.SetPipe(INTEL_PIPE_B);
				if (info.device_type.InGroup(INTEL_GROUP_HAS))
					which.SetPipe(INTEL_PIPE_C);
				intel_enable_interrupts(info, which, true);
			}
		}
	}
	if (status < B_OK) {
		// There is no interrupt reserved for us, or we couldn't install our
		// interrupt handler, let's fake the vblank interrupt for our clients
		// using a timer interrupt
		info.fake_interrupts = true;

		// TODO: fake interrupts!
		ERROR("Fake interrupt mode (no PCI interrupt line assigned\n");
		status = B_ERROR;
	}

	if (status < B_OK) {
		for (uint32 i = 0; i < 3; i++) {
			if (info.shared_info->haswell_pipe_vblank_sem[i] >= B_OK) {
				delete_sem(info.shared_info->haswell_pipe_vblank_sem[i]);
				info.shared_info->haswell_pipe_vblank_sem[i] = B_BAD_SEM_ID;
			}
		}
		delete_sem(info.shared_info->vblank_sem);
		info.shared_info->vblank_sem = B_ERROR;
	}
}


//	#pragma mark -


static intel_graphics_allocation*
find_graphics_allocation(intel_info& info, addr_t base)
{
	for (intel_graphics_allocation* allocation = info.graphics_allocations;
			allocation != NULL; allocation = allocation->next) {
		if (allocation->base == base)
			return allocation;
	}
	return NULL;
}


status_t
intel_free_memory(intel_info &info, addr_t base, bool userRequest)
{
	if (info.graphics_allocation_lock < B_OK)
		return B_NO_INIT;

	status_t status = acquire_sem(info.graphics_allocation_lock);
	if (status != B_OK)
		return status;

	intel_graphics_allocation** link = &info.graphics_allocations;
	while (*link != NULL && (*link)->base != base)
		link = &(*link)->next;
	if (*link == NULL) {
		release_sem(info.graphics_allocation_lock);
		return B_BAD_VALUE;
	}

	intel_graphics_allocation* allocation = *link;

	if (userRequest) {
		thread_info threadInfo;
		if (!allocation->user_freeable
			|| get_thread_info(find_thread(NULL), &threadInfo) != B_OK
			|| allocation->owner_team != threadInfo.team) {
			release_sem(info.graphics_allocation_lock);
			return B_NOT_ALLOWED;
		}
	}

	// A display reference is a kernel-owned lifetime hold. The GART range
	// cannot be returned while any plane/cursor transaction may still fetch it.
	if (!haswell_display_reference_can_free(
			allocation->display_references)) {
		release_sem(info.graphics_allocation_lock);
		return B_BUSY;
	}

	status = gGART->free_memory(info.aperture, base);
	if (status == B_OK) {
		*link = allocation->next;
		free(allocation);
	}

	release_sem(info.graphics_allocation_lock);
	return status;
}


/*
 * Acquire/release a kernel-owned reference to a user graphics allocation.
 * The allocation registry lock serializes this operation with free_memory(),
 * so a successful pin makes a concurrent free fail with B_BUSY. Only the
 * creating team may change references for its own user-freeable allocation.
 */
status_t
intel_update_display_reference(intel_info& info, addr_t base, bool acquire)
{
	if (!intel_is_hd4600(info))
		return B_NOT_SUPPORTED;
	if (base == 0 || info.graphics_allocation_lock < B_OK)
		return B_BAD_VALUE;

	thread_info threadInfo;
	if (get_thread_info(find_thread(NULL), &threadInfo) != B_OK)
		return B_ERROR;

	status_t status = acquire_sem(info.graphics_allocation_lock);
	if (status != B_OK)
		return status;

	intel_graphics_allocation* allocation = find_graphics_allocation(info, base);
	if (allocation == NULL || !allocation->user_freeable
		|| allocation->owner_team != threadInfo.team) {
		status = B_NOT_ALLOWED;
	} else if (acquire) {
		status = haswell_display_reference_acquire(
			allocation->display_references) ? B_OK : B_BUSY;
	} else {
		status = haswell_display_reference_release(
			allocation->display_references) ? B_OK : B_BAD_VALUE;
	}

	release_sem(info.graphics_allocation_lock);
	return status;
}


status_t
intel_allocate_memory(intel_info &info, size_t size, size_t alignment,
	uint32 flags, addr_t* _base, phys_addr_t* _physicalBase,
	bool userFreeable)
{
	if (info.graphics_allocation_lock < B_OK)
		return B_NO_INIT;

	team_id ownerTeam = -1;
	if (userFreeable) {
		thread_info threadInfo;
		if (get_thread_info(find_thread(NULL), &threadInfo) != B_OK)
			return B_ERROR;
		ownerTeam = threadInfo.team;
	}

	addr_t base = 0;
	status_t status = gGART->allocate_memory(info.aperture, size, alignment,
		flags, &base, _physicalBase);
	if (status != B_OK)
		return status;

	intel_graphics_allocation* allocation
		= (intel_graphics_allocation*)malloc(sizeof(intel_graphics_allocation));
	if (allocation == NULL) {
		gGART->free_memory(info.aperture, base);
		return B_NO_MEMORY;
	}

	allocation->base = base;
	allocation->size = size;
	allocation->user_freeable = userFreeable;
	allocation->owner_team = ownerTeam;
	allocation->display_references = 0;

	status = acquire_sem(info.graphics_allocation_lock);
	if (status != B_OK) {
		free(allocation);
		gGART->free_memory(info.aperture, base);
		return status;
	}

	allocation->next = info.graphics_allocations;
	info.graphics_allocations = allocation;
	release_sem(info.graphics_allocation_lock);

	*_base = base;
	return B_OK;
}


static void
unmap_aperture_after_init_failure(intel_info& info)
{
	status_t status = gGART->unmap_aperture(info.aperture);
	if (status != B_OK) {
		ERROR("Unable to unmap Intel GGTT aperture after init failure (%"
			B_PRId32 "); retaining device and GART state\n", status);
		info.aperture_pinned = true;
	}
}


// Refuse to reuse GGTT storage if a previous driver instance left BCS
// enabled. Stop Ring contains further fetches, but without the old driver's
// completion record we cannot prove its in-flight memory accesses retired;
// therefore the aperture remains pinned and initialization fails.
static bool
contain_stale_haswell_bcs(intel_info& info)
{
	uint32 control = INTEL_BLITTER_RING_BUFFER + RING_BUFFER_CONTROL;
	uint32 controlValue = read32(info, control);
	if (controlValue == UINT32_MAX) {
		info.aperture_pinned = true;
		ERROR("Unable to read Haswell BCS ring control; pinning GGTT\n");
		return false;
	}
	if ((controlValue & INTEL_RING_BUFFER_ENABLED) == 0)
		return true;

	write32(info, INTEL_BCS_MI_MODE,
		INTEL_BCS_MI_MODE_STOP_RING_MASK | INTEL_BCS_MI_MODE_STOP_RING);
	(void)read32(info, INTEL_BCS_MI_MODE);

	bigtime_t deadline = system_time() + 1000000;
	bool ringIdle = false;
	while (system_time() < deadline) {
		if ((read32(info, INTEL_BCS_MI_MODE)
				& INTEL_BCS_MI_MODE_RING_IDLE) != 0) {
			ringIdle = true;
			break;
		}
		snooze(50);
	}

	if (ringIdle) {
		write32(info, control, 0);
		(void)read32(info, control);
	}

	info.aperture_pinned = true;
	ERROR("Haswell BCS was left enabled by a previous instance "
		"(ringIdle=%d); refusing CPU-only initialization and pinning GGTT\n",
		ringIdle);
	return false;
}


/*
 * Valleyview/Cherryview CCK reads use the IOSF sideband mailbox. Keep the
 * mailbox transaction in the kernel, serialize it, and never expose an
 * unverified clock to the accelerant.
 */
static status_t
intel_vlv_iosf_transaction_locked(intel_info& info, uint32 deviceFunction,
	uint32 port, uint32 opcode, uint32 address, uint32* _value)
{
	const uint32 requestRegister = 0x2100 | REGS_SOUTH_SHARED;
	const uint32 dataRegister = 0x2104 | REGS_SOUTH_SHARED;
	const uint32 addressRegister = 0x2108 | REGS_SOUTH_SHARED;
	const bool isRead = opcode == 0x00 || opcode == 0x06;

	if (_value == NULL || deviceFunction > 0xff || port > 0xff
		|| (opcode != 0x00 && opcode != 0x01
			&& opcode != 0x06 && opcode != 0x07))
		return B_BAD_VALUE;

	// IOSF standard-MMIO transactions are used for DPIO (opcodes 0/1);
	// private-register transactions are used for CCK (opcodes 6/7). The
	// caller must hold info.sideband_lock. DPIO callers must also ensure the
	// PHY CRI clock is running and the relevant panel/PLL locks are released.
	const uint32 request = (deviceFunction << 24) | (opcode << 16)
		| (port << 8) | (0xf << 4) | 1;

	// Keep the mailbox transaction non-blocking once the sideband semaphore
	// is held. Voluntarily sleeping while polling only delays completion
	// observation and extends the time other sideband users wait for the
	// serialized mailbox. Use bounded, monotonic-time polling instead.
	const bigtime_t idleDeadline = system_time() + 5000;
	while ((read32(info, requestRegister) & 1) != 0) {
		if (system_time() >= idleDeadline)
			return B_TIMED_OUT;
	}

	write32(info, addressRegister, address);
	write32(info, dataRegister, isRead ? 0 : *_value);
	write32(info, requestRegister, request);

	const bigtime_t completionDeadline = system_time() + 10000;
	while ((read32(info, requestRegister) & 1) != 0) {
		if (system_time() >= completionDeadline)
			return B_TIMED_OUT;
	}

	if (isRead)
		*_value = read32(info, dataRegister);
	return B_OK;
}


static status_t
intel_vlv_cck_read_locked(intel_info& info, uint32 address, uint32* _value)
{
	// IOSF_PORT_CCK = 0x14, PCI function 0, private-register read opcode.
	return intel_vlv_iosf_transaction_locked(info, 0, 0x14, 0x06,
		address, _value);
}


/*
 * ValleyView DPIO uses standard-MMIO IOSF transactions on IOSF_PORT_DPIO.
 * The DPIO register address itself selects the pipe/common-lane channel or
 * port PCS/TX channel; the IOSF port selects the shared ValleyView PHY.
 *
 * The caller must hold sideband_lock and must have enabled the PHY CRI clock.
 * PLL/panel sequencing and cross-pipe/port routing are deliberately left to
 * the caller; these accessors do not make an otherwise unsafe register
 * sequence safe.
 */
status_t
intel_vlv_dpio_read_locked(intel_info& info, uint32 address, uint32* _value)
{
	if (!info.device_type.InGroup(INTEL_GROUP_VLV) || _value == NULL
		|| (address & 3) != 0 || info.sideband_lock < B_OK)
		return B_BAD_VALUE;
	if (!info.vlv_dpio_cri_clock_enabled
		|| !info.vlv_dpio_power_well_enabled)
		return B_NOT_ALLOWED;

	return intel_vlv_iosf_transaction_locked(info, 0, 0x12, 0x00,
		address, _value);
}


status_t
intel_vlv_dpio_write_locked(intel_info& info, uint32 address, uint32 value)
{
	if (!info.device_type.InGroup(INTEL_GROUP_VLV)
		|| (address & 3) != 0 || info.sideband_lock < B_OK)
		return B_BAD_VALUE;
	if (!info.vlv_dpio_cri_clock_enabled
		|| !info.vlv_dpio_power_well_enabled)
		return B_NOT_ALLOWED;

	return intel_vlv_iosf_transaction_locked(info, 0, 0x12, 0x01,
		address, &value);
}

static status_t
intel_read_vlv_hraw_clock(intel_info& info, uint32* _clockHz)
{
	if (_clockHz == NULL || info.sideband_lock < B_OK)
		return B_BAD_VALUE;

	status_t status = acquire_sem(info.sideband_lock);
	if (status != B_OK)
		return status;

	uint32 fuseValue = 0;
	uint32 clockControl = 0;
	status = intel_vlv_cck_read_locked(info, 0x08, &fuseValue);
	if (status == B_OK)
		status = intel_vlv_cck_read_locked(info, 0x6c, &clockControl);

	release_sem(info.sideband_lock);
	if (status != B_OK)
		return status;

	if (!intel_vlv_cck_hraw_clock(fuseValue, clockControl, _clockHz))
		return B_BUSY;

	return B_OK;
}


status_t
intel_extreme_init(intel_info &info)
{
	CALLED();
	// Do not remap/reuse GGTT storage after an unclean teardown.
	if (info.aperture_pinned)
		return B_BUSY;

	info.graphics_allocations = NULL;
	info.graphics_allocation_lock = B_BAD_SEM_ID;
	info.sideband_lock = B_BAD_SEM_ID;
	info.vlv_dpio_cri_clock_enabled = false;
	info.vlv_dpio_power_well_enabled = false;

	info.aperture = gGART->map_aperture(info.pci->bus, info.pci->device,
		info.pci->function, 0, &info.aperture_base);
	if (info.aperture < B_OK) {
		ERROR("error: could not map GART aperture! (%s)\n",
			strerror(info.aperture));
		return info.aperture;
	}

	// Validate the aperture metadata before creating any allocations or
	// detaching areas. The accelerant relies on this size and physical base
	// matching the GART's actual (possibly GGTT-capacity-limited) mapping.
	aperture_info apertureInfo;
	status_t apertureInfoStatus = gGART->get_aperture_info(info.aperture,
		&apertureInfo);
	if (apertureInfoStatus != B_OK) {
		ERROR("error: could not query GART aperture metadata (%" B_PRId32
			")\n", apertureInfoStatus);
		unmap_aperture_after_init_failure(info);
		return apertureInfoStatus;
	}

	info.graphics_allocation_lock = create_sem(1,
		"intel extreme graphics allocation registry");
	if (info.graphics_allocation_lock < B_OK) {
		unmap_aperture_after_init_failure(info);
		return info.graphics_allocation_lock;
	}

	AreaKeeper sharedCreator;
	info.shared_area = sharedCreator.Create("intel extreme shared info",
		(void**)&info.shared_info, B_ANY_KERNEL_ADDRESS,
		ROUND_TO_PAGE_SIZE(sizeof(intel_shared_info)) + 3 * B_PAGE_SIZE,
		B_FULL_LOCK,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_CLONEABLE_AREA);
	if (info.shared_area < B_OK) {
		ERROR("error: could not create shared area!\n");
		unmap_aperture_after_init_failure(info);
		delete_sem(info.graphics_allocation_lock);
		info.graphics_allocation_lock = B_BAD_SEM_ID;
		return info.shared_area;
	}

	// enable power
	gPCI->set_powerstate(info.pci->bus, info.pci->device, info.pci->function,
		PCI_pm_state_d0);

	memset((void*)info.shared_info, 0, sizeof(intel_shared_info));
	info.shared_info->vblank_sem = B_BAD_SEM_ID;
	for (uint32 i = 0; i < 3; i++)
		info.shared_info->haswell_pipe_vblank_sem[i] = B_BAD_SEM_ID;

	int mmioIndex = 1;
	if (info.device_type.Generation() >= 3) {
		// For some reason Intel saw the need to change the order of the
		// mappings with the introduction of the i9xx family
		mmioIndex = 0;
	}

	// evaluate driver settings, if any

	bool hardwareCursor;
	read_settings(hardwareCursor);

	// memory mapped I/O

	// TODO: registers are mapped twice (by us and intel_gart), maybe we
	// can share it between the drivers

	phys_addr_t addr = info.pci->u.h0.base_registers[mmioIndex];
	uint64 barSize = info.pci->u.h0.base_register_sizes[mmioIndex];
	if ((info.pci->u.h0.base_register_flags[mmioIndex] & PCI_address_type) == PCI_address_type_64) {
		addr |= (uint64)info.pci->u.h0.base_registers[mmioIndex + 1] << 32;
		barSize |= (uint64)info.pci->u.h0.base_register_sizes[mmioIndex + 1] << 32;
	}
	AreaKeeper mmioMapper;
	info.registers_area = mmioMapper.Map("intel extreme mmio", addr, barSize,
		B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_CLONEABLE_AREA,
		(void**)&info.registers);
	if (mmioMapper.InitCheck() < B_OK) {
		ERROR("error: could not map memory I/O!\n");
		unmap_aperture_after_init_failure(info);
		delete_sem(info.graphics_allocation_lock);
		info.graphics_allocation_lock = B_BAD_SEM_ID;
		return info.registers_area;
	}

	// Enable PCI memory decoding before probing the stale BCS register.
	set_pci_config(info.pci, PCI_command, 2,
		get_pci_config(info.pci, PCI_command, 2) | PCI_command_memory);

	if (intel_is_hd4600(info) && !contain_stale_haswell_bcs(info)) {
		delete_sem(info.graphics_allocation_lock);
		info.graphics_allocation_lock = B_BAD_SEM_ID;
		return B_BUSY;
	}

	if (info.device_type.InGroup(INTEL_GROUP_VLV)
		|| info.device_type.InGroup(INTEL_GROUP_CHV)) {
		info.sideband_lock = create_sem(1, "intel extreme IOSF sideband");
		if (info.sideband_lock < B_OK) {
			unmap_aperture_after_init_failure(info);
			delete_sem(info.graphics_allocation_lock);
			info.graphics_allocation_lock = B_BAD_SEM_ID;
			return info.sideband_lock;
		}
	}

	bool hasPCH = (info.pch_info != INTEL_PCH_NONE);

	ERROR("Init Intel generation %d GPU %s PCH split.\n",
		info.device_type.Generation(), hasPCH ? "with" : "without");

	uint32* blocks = info.shared_info->register_blocks;
	blocks[REGISTER_BLOCK(REGS_FLAT)] = 0;

	// setup the register blocks for the different architectures
	if (hasPCH) {
		// PCH based platforms (IronLake through ultra-low-power Broadwells)
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]
			= PCH_NORTH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]
			= PCH_NORTH_PIPE_AND_PORT_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]
			= PCH_NORTH_PLANE_CONTROL_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]
			= PCH_SOUTH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]
			= PCH_SOUTH_TRANSCODER_AND_PORT_REGISTER_BASE;
	} else {
		// (G)MCH/ICH based platforms
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]
			= MCH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]
			= MCH_PIPE_AND_PORT_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]
			= MCH_PLANE_CONTROL_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]
			= ICH_SHARED_REGISTER_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]
			= ICH_PORT_REGISTER_BASE;
	}

	// ValleyView/CherryView place the display engine at +0x180000
	// in BAR0. The north pipe/port and plane-control blocks are display
	// register windows too; leave NORTH_SHARED unshifted because it also
	// contains graphics/GTT registers outside the display PRM.
	if (info.device_type.InGroup(INTEL_GROUP_VLV)
		|| info.device_type.InGroup(INTEL_GROUP_CHV)) {
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)] += VLV_DISPLAY_BASE;
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)] += VLV_DISPLAY_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)] += VLV_DISPLAY_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)] += VLV_DISPLAY_BASE;
	}

	if (info.device_type.InGroup(INTEL_GROUP_VLV)) {
		status_t criStatus = intel_vlv_enable_dpio_cri_clock(info);
		if (criStatus != B_OK) {
			ERROR("unable to enable ValleyView DPIO CRI clock (%" B_PRId32
				"); keeping DPIO access disabled\n", criStatus);
		}
	}


	TRACE("REGS_NORTH_SHARED: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_SHARED)]);
	TRACE("REGS_NORTH_PIPE_AND_PORT: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_PIPE_AND_PORT)]);
	TRACE("REGS_NORTH_PLANE_CONTROL: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_NORTH_PLANE_CONTROL)]);
	TRACE("REGS_SOUTH_SHARED: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)]);
	TRACE("REGS_SOUTH_TRANSCODER_PORT: 0x%" B_PRIx32 "\n",
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)]);

	// make sure bus master, memory-mapped I/O, and frame buffer is enabled
	set_pci_config(info.pci, PCI_command, 2, get_pci_config(info.pci,
		PCI_command, 2) | PCI_command_io | PCI_command_memory
		| PCI_command_master);

	// reserve ring buffer memory (currently, this memory is placed in
	// the graphics memory), but this could bring us problems with
	// write combining...

	ring_buffer &primary = info.shared_info->primary_ring_buffer;
	primary.base = NULL;
	primary.register_base = 0;
	primary.offset = 0;
	primary.size = 0;
	primary.position = 0;
	primary.space_left = 0;
	if (intel_allocate_memory(info, 16 * B_PAGE_SIZE, 0, 0,
			(addr_t*)&primary.base) == B_OK) {
		primary.register_base = INTEL_PRIMARY_RING_BUFFER;
		primary.size = 16 * B_PAGE_SIZE;
		primary.offset = (addr_t)primary.base - info.aperture_base;
	}


	// Enable clock gating
	intel_en_gating(info);

	// Enable automatic gpu downclocking if we can to save power
	intel_en_downclock(info);

	// no errors, so keep areas and mappings
	sharedCreator.Detach();
	mmioMapper.Detach();

	info.shared_info->registers_area = info.registers_area;
	info.shared_info->graphics_memory = (uint8*)info.aperture_base;
	info.shared_info->physical_graphics_memory = apertureInfo.physical_base;
	info.shared_info->graphics_memory_size = apertureInfo.size;
	info.shared_info->frame_buffer = 0;
	info.shared_info->dpms_mode = B_DPMS_ON;
	info.shared_info->min_brightness = 2;
	info.shared_info->internal_crt_support = true;
	info.shared_info->pch_info = info.pch_info;
	info.shared_info->backlight_pch_high_performance
		= info.pch_high_performance;
	info.shared_info->device_type = info.device_type;
	info.shared_info->haswell_hd4600 = info.pci != NULL
		&& info.pci->vendor_id == 0x8086 && info.pci->device_id == 0x0412;

	// Pull VBIOS info for later use
	info.shared_info->got_vbt = parse_vbt_from_bios(info.shared_info);

	/* at least 855gm can't drive more than one head at time */
	if (info.device_type.InFamily(INTEL_FAMILY_8xx))
		info.shared_info->single_head_locked = 1;

	if (info.device_type.InGroup(INTEL_GROUP_VLV)) {
		// ValleyView has its own DPIO DPLL, not the Gen6/Gen7 pipe DPLL.
		// Linux i915's vlv_crtc_compute_clock() uses a 100 MHz DPIO
		// reference for ValleyView PLL calculation, with output dot clocks
		// constrained to 25-270 MHz and VCO to 4-6 GHz. The port-specific
		// SSC/bend source selection belongs to DPIO PHY programming; do not
		// feed the legacy 27 MHz HDMI/DP reference into the VLV divider math.
		info.shared_info->pll_info.reference_frequency = 100000;
		info.shared_info->pll_info.max_frequency = 270000;
		info.shared_info->pll_info.min_frequency = 25000;
	} else if (info.device_type.InFamily(INTEL_FAMILY_SER5)) {
		info.shared_info->pll_info.reference_frequency = 120000;// 120 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 20000;		// 20 MHz
	} else if (info.device_type.InFamily(INTEL_FAMILY_9xx)) {
		info.shared_info->pll_info.reference_frequency = 96000;	// 96 MHz
		info.shared_info->pll_info.max_frequency = 400000;
			// 400 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 20000;		// 20 MHz
	} else if (info.device_type.HasDDI() && (info.device_type.Generation() <= 8)) {
		info.shared_info->pll_info.reference_frequency = 135000;// 135 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else if ((info.device_type.Generation() >= 9) &&
				info.device_type.InGroup(INTEL_GROUP_SKY)) {
		info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else if (info.device_type.Generation() >= 9) {
		uint32 refInfo =
			(read32(info, ICL_DSSM) & ICL_DSSM_REF_FREQ_MASK) >> ICL_DSSM_REF_FREQ_SHIFT;
		switch (refInfo) {
			case ICL_DSSM_24000:
				info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
				break;
			case ICL_DSSM_19200:
				info.shared_info->pll_info.reference_frequency = 19200;	// 19.2 MHz
				break;
			case ICL_DSSM_38400:
				info.shared_info->pll_info.reference_frequency = 38400;	// 38.4 MHz
				break;
			default:
				ERROR("error: unknown ref. freq. strap, using 24Mhz! %" B_PRIx32 "\n", refInfo);
				info.shared_info->pll_info.reference_frequency = 24000;	// 24 MHz
				break;
		}
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	} else {
		info.shared_info->pll_info.reference_frequency = 48000;	// 48 MHz
		info.shared_info->pll_info.max_frequency = 350000;
			// 350 MHz RAM DAC speed
		info.shared_info->pll_info.min_frequency = 25000;		// 25 MHz
	}

	info.shared_info->pll_info.divisor_register = INTEL_DISPLAY_A_PLL_DIVISOR_0;

#ifdef __HAIKU__
	strlcpy(info.shared_info->device_identifier, info.device_identifier,
		sizeof(info.shared_info->device_identifier));
#else
	strcpy(info.shared_info->device_identifier, info.device_identifier);
#endif

	// setup overlay registers

	status_t status = intel_allocate_memory(info, B_PAGE_SIZE, 0,
		intel_uses_physical_overlay(*info.shared_info)
				? B_APERTURE_NEED_PHYSICAL : 0,
		(addr_t*)&info.overlay_registers,
		&info.shared_info->physical_overlay_registers);
	if (status == B_OK) {
		info.shared_info->overlay_offset = (addr_t)info.overlay_registers
			- info.aperture_base;
		TRACE("Overlay registers mapped at 0x%" B_PRIx32 " = %p - %"
			B_PRIxADDR " (%" B_PRIxPHYSADDR ")\n",
			info.shared_info->overlay_offset, info.overlay_registers,
			info.aperture_base, info.shared_info->physical_overlay_registers);
		init_overlay_registers(info.overlay_registers);
	} else {
		ERROR("error: could not allocate overlay memory! %s\n",
			strerror(status));
	}

	// Allocate hardware status page and the cursor memory
	TRACE("Allocating hardware status page");

	if (intel_allocate_memory(info, B_PAGE_SIZE, 0, B_APERTURE_NEED_PHYSICAL,
			(addr_t*)info.shared_info->status_page,
			&info.shared_info->physical_status_page) == B_OK) {
		// TODO: set status page
	}
	// Only Haswell has a runtime cursor implementation. Do not allocate a
	// one-page legacy cursor surface for older platforms: i845/i865 need a
	// variable-size ARGB image and i9xx needs up to 256x256x4 bytes. Their
	// register paths remain deliberately disabled until those allocations,
	// address semantics, and vblank retirement rules are implemented.
	if (hardwareCursor && info.device_type.InGroup(INTEL_GROUP_HAS)) {
		// Haswell supports up to a 256x256 ARGB cursor (256KiB), plus
		// two guard PTEs. Reserve another 64KiB for worst-case alignment
		// padding when selecting the 64KiB-aligned GGTT surface.
		const size_t cursorSize = 64 * 1024 + 66 * B_PAGE_SIZE;
		addr_t cursorAllocationBase = 0;
		status_t cursorStatus = intel_allocate_memory(info, cursorSize,
			B_PAGE_SIZE, B_APERTURE_NON_RESERVED, &cursorAllocationBase,
			&info.shared_info->physical_cursor_memory);
		if (cursorStatus == B_OK) {
			if (cursorAllocationBase < info.aperture_base) {
				ERROR("invalid Haswell cursor allocation address\n");
			} else {
				addr_t allocationOffset = cursorAllocationBase
					- info.aperture_base;
				addr_t cursorOffset = (allocationOffset + 0xffff)
					& ~(addr_t)0xffff;
				if (cursorOffset == 0)
					cursorOffset = 64 * 1024;
				addr_t padding = cursorOffset - allocationOffset;
				if (padding + 66 * B_PAGE_SIZE <= cursorSize
					&& cursorOffset <= UINT32_MAX
					&& cursorOffset + 66 * B_PAGE_SIZE
						<= info.aperture_size) {
					info.shared_info->cursor_allocation_base
						= cursorAllocationBase;
					info.shared_info->cursor_allocation_size
						= cursorSize;
					info.shared_info->cursor_buffer_offset
						= (uint32)cursorOffset;
					info.shared_info->cursor_memory
						= (uint8*)(info.aperture_base + cursorOffset);
				} else {
					ERROR("unable to align Haswell cursor surface in GGTT aperture\n");
				}
			}
		}
	}

	edid1_info* edidInfo = (edid1_info*)get_boot_item(VESA_EDID_BOOT_INFO,
		NULL);
	if (edidInfo != NULL) {
		info.shared_info->has_vesa_edid_info = true;
		memcpy(&info.shared_info->vesa_edid_info, edidInfo, sizeof(edid1_info));
	}

	init_interrupt_handler(info);

	// Keep unknown clocks explicit; some pre-PCH platforms require a
	// platform-specific clock source rather than PCH_RAWCLK_FREQ.
	info.shared_info->hraw_clock = 0;
	info.shared_info->hw_cdclk = 0;
	if (info.device_type.InGroup(INTEL_GROUP_VLV)
		|| info.device_type.InGroup(INTEL_GROUP_CHV)) {
		uint32 hrawClock = 0;
		status_t clockStatus = intel_read_vlv_hraw_clock(info, &hrawClock);
		if (clockStatus == B_OK) {
			info.shared_info->hraw_clock = hrawClock;
			TRACE("%s: VLV/CHV CCK rawclk rate: %" B_PRIu32 " Hz\n",
				__func__, hrawClock);
		} else {
			ERROR("%s: unable to validate VLV/CHV CCK raw clock (%" B_PRId32
				"); keeping it unknown\n", __func__, clockStatus);
		}
	}
	if (hasPCH) {
		if (info.shared_info->pch_info == INTEL_PCH_APL) {
			// Apollo Lake/Broxton uses DDI links; it has no FDI link clock.
			info.shared_info->fdi_link_frequency = 0;
		} else if (info.device_type.Generation() == 5) {
			info.shared_info->fdi_link_frequency = (read32(info, FDI_PLL_BIOS_0)
				& FDI_PLL_FB_CLOCK_MASK) + 2;
			info.shared_info->fdi_link_frequency *= 100;
		} else {
			info.shared_info->fdi_link_frequency = 2700;
		}
		if (info.shared_info->pch_info >= INTEL_PCH_CNP
			&& info.shared_info->pch_info != INTEL_PCH_APL
			&& info.shared_info->pch_info <= INTEL_PCH_ADP) {
			// Cannon Lake through Alder Lake select a 24 MHz or 19.2 MHz
			// display raw clock using the SFUSE strap. Apollo Lake is BXT
			// and uses its separate 19.2 MHz PWM clock model; retain its
			// firmware-programmed RAWCLK_FREQ value below.
			info.shared_info->hraw_clock
				= (read32(info, SFUSE_STRAP) & SFUSE_STRAP_RAW_FREQUENCY)
					? 24000000 : 19200000;
		} else {
			info.shared_info->hraw_clock = (read32(info, PCH_RAWCLK_FREQ)
				& RAWCLK_FREQ_MASK) * 1000;
		}
		TRACE("%s: rawclk rate: %" B_PRIu32 " Hz\n", __func__,
			info.shared_info->hraw_clock);
	} else {
		info.shared_info->fdi_link_frequency = 0;

		// Gen3+ HRAWCLK is one quarter of the FSB strap frequency.
		// CLKCFG lives in the MCHBAR mirror at graphics MMIO + 0x10c00.
		if (info.device_type.Generation() >= 3
			&& info.device_type.Generation() <= 4) {
			uint16 hostBridgeVendor = gPCI->read_pci_config(0, 0, 0,
				0x00, 2);
			// 945/Pineview use MCHBAR 0x44; G33 and Gen4 use 0x48.
			// 915G/GM instead gate MCHBAR through DEVEN bit 28.
			uint16 mchbarOffset = 0x44;
			uint32 enableMask = 1;
			if (info.device_type.IsModel(INTEL_MODEL_915)
				|| info.device_type.IsModel(INTEL_MODEL_915M)) {
				// 915G/GM use DEVEN.MCHBAR_EN instead of MCHBAREN.
				mchbarOffset = 0x54;
				enableMask = 1 << 28;
			} else if (info.device_type.Generation() >= 4
				|| info.device_type.IsModel(INTEL_MODEL_G33)) {
				// G33 uses the 965-style MCHBAR config location despite its
				// Gen3 display engine classification.
				mchbarOffset = 0x48;
			}

			uint32 mchbarConfig = 0xffffffff;
			if (hostBridgeVendor == 0x8086) {
				mchbarConfig = gPCI->read_pci_config(0, 0, 0,
					mchbarOffset, 4);
			}

			const uint32 clkcfgOffset = 0x10000 + 0xc00;
			const uint32 mmioSize = info.pci->u.h0.base_register_sizes[0];
			if (intel_legacy_mchbar_enabled(mchbarConfig, enableMask)
				&& info.registers != 0
				&& mmioSize >= clkcfgOffset + sizeof(uint32)) {
				uint32 clkcfg = *(volatile uint32*)(info.registers
					+ clkcfgOffset);
				uint32 hrawClock = 0;
				if (intel_i9xx_hrawclk(clkcfg,
						info.device_type.IsMobile()
							|| info.device_type.InGroup(INTEL_GROUP_PIN),
						&hrawClock)) {
					info.shared_info->hraw_clock = hrawClock;
					TRACE("%s: CLKCFG 0x%08" B_PRIx32 " selects HRAWCLK "
						"%" B_PRIu32 " Hz\n", __func__, clkcfg, hrawClock);
				} else {
					ERROR("%s: unable to decode HRAWCLK from CLKCFG "
						"0x%08" B_PRIx32 "; keeping HRAWCLK unknown\n",
						__func__, clkcfg);
				}
			} else {
				TRACE("%s: Gen3+ MCHBAR mirror unavailable; keeping "
					"HRAWCLK unknown\n", __func__);
			}
		}

		// i830 has a fixed display clock. The i845G shares the old
		// 83x device group but does not use the i830 fixed-clock profile.
		if (info.pci->device_id == 0x3582
			|| info.pci->device_id == 0x358e) {
			// HPLLCC belongs to host-bridge function 3, not the graphics
			// function. Match Linux i85x's read-only PCI config access.
			uint16 hpllcc = gPCI->read_pci_config(info.pci->bus, 0, 3,
				0xc0, 2);
			uint32 cdclk = 0;
			if (intel_i85x_cdclk(hpllcc, info.pci->revision, &cdclk)) {
				info.shared_info->hw_cdclk = cdclk;
				TRACE("%s: i85x HPLLCC 0x%04x selects CDCLK %" B_PRIu32
					" kHz\n", __func__, hpllcc, cdclk);
			} else {
				ERROR("%s: unable to decode i85x HPLLCC 0x%04x; "
					"keeping CDCLK unknown\n", __func__, hpllcc);
			}
		} else if (info.pci->device_id == 0x2562) {
			// Linux i915 identifies i845G CDCLK as a fixed 200 MHz.
			uint32 cdclk = 0;
			if (intel_i845_cdclk(&cdclk))
				info.shared_info->hw_cdclk = cdclk;
		} else if (info.pci->device_id == 0x2572) {
			uint32 cdclk = 0;
			if (intel_i865_cdclk(&cdclk))
				info.shared_info->hw_cdclk = cdclk;
		} else if (info.pci->device_id == 0x3577) {
			uint32 cdclk = 0;
			if (intel_i830_cdclk(&cdclk))
				info.shared_info->hw_cdclk = cdclk;
		} else if (info.device_type.IsModel(INTEL_MODEL_915)) {
			info.shared_info->hw_cdclk = 333333;
		} else if (info.device_type.IsModel(INTEL_MODEL_945)) {
			info.shared_info->hw_cdclk = 400000;
		} else if (info.device_type.IsModel(INTEL_MODEL_965)) {
			// i965G desktop uses a fixed 400 MHz display core clock.
			uint32 cdclk = 0;
			if (intel_i965g_cdclk(&cdclk))
				info.shared_info->hw_cdclk = cdclk;
		} else if (info.device_type.IsModel(INTEL_MODEL_915M)
			|| info.device_type.IsModel(INTEL_MODEL_945M)
			|| info.device_type.InGroup(INTEL_GROUP_PIN)) {
			// GCFGC is a read-only platform strap at PCI config offset F0.
			// Do not infer a clock from an unknown/all-ones config response.
			uint16 gcfgc = get_pci_config(info.pci, 0xf0, 2);
			uint32 cdclk = 0;
			bool validClock = false;
			if (info.device_type.IsModel(INTEL_MODEL_915M)) {
				validClock = intel_i915gm_cdclk(gcfgc, &cdclk);
			} else if (info.device_type.IsModel(INTEL_MODEL_945M)) {
				validClock = intel_i945gm_cdclk(gcfgc, &cdclk);
			} else {
				validClock = intel_pineview_cdclk(gcfgc, &cdclk);
			}
			if (validClock) {
				info.shared_info->hw_cdclk = cdclk;
				TRACE("%s: legacy GCFGC 0x%04x selects CDCLK %" B_PRIu32
					" kHz\n", __func__, gcfgc, cdclk);
			} else {
				ERROR("%s: unable to decode legacy GCFGC 0x%04x; "
					"keeping CDCLK unknown\n", __func__, gcfgc);
			}
		} else if (info.device_type.IsModel(INTEL_MODEL_965M)
			|| info.device_type.IsModel(INTEL_MODEL_G33)
			|| info.device_type.IsModel(INTEL_MODEL_G45)
			|| info.device_type.IsModel(INTEL_MODEL_GM45)) {
			// G33 and Gen4 HPLL VCO straps are exposed through the MCHBAR
			// mirror in graphics MMIO. This path only reads; never reprogram it.
			intel_legacy_hpll_platform platform;
			if (info.device_type.IsModel(INTEL_MODEL_965M)) {
				platform = INTEL_LEGACY_HPLL_I965GM;
			} else if (info.device_type.IsModel(INTEL_MODEL_G33)) {
				platform = INTEL_LEGACY_HPLL_G33;
			} else if (info.device_type.IsModel(INTEL_MODEL_G45)) {
				platform = INTEL_LEGACY_HPLL_G45;
			} else {
				platform = INTEL_LEGACY_HPLL_GM45;
			}

			// The Haiku PCI API reports BAR sizes as uint32 values.
			const uint32 mmioSize = info.pci->u.h0.base_register_sizes[0];
			const uint32 hpllOffset = 0x10000
				+ (info.device_type.IsMobile() ? 0xc0f : 0xc38);

			// These HPLL platforms use the 965-style MCHBAR config
			// register at 0x48, including G33.
			uint16 mchbarOffset = 0x48;
			uint16 hostBridgeVendor = gPCI->read_pci_config(0, 0, 0, 0x00, 2);
			uint32 mchbarConfig = 0xffffffff;
			if (hostBridgeVendor == 0x8086) {
				mchbarConfig = gPCI->read_pci_config(0, 0, 0,
					mchbarOffset, 4);
			}
			if (!intel_legacy_mchbar_enabled(mchbarConfig)) {
				ERROR("%s: host MCHBAR is absent or disabled (vendor 0x%04x, "
					"config 0x%08" B_PRIx32 "); keeping CDCLK unknown\n",
					__func__, hostBridgeVendor, mchbarConfig);
			} else if (info.registers != 0
				&& mmioSize >= hpllOffset + 1) {
				// HPLLVCO_MOBILE is byte-aligned at 0xc0f. Use an 8-bit
				// volatile access for both register variants.
				uint8 hpll = *(volatile uint8*)(info.registers + hpllOffset);
				uint16 gcfgc = get_pci_config(info.pci, 0xf0, 2);
				uint32 cdclk = 0;
				if (intel_legacy_cdclk(hpll & 0x7, gcfgc, platform,
						&cdclk)) {
					info.shared_info->hw_cdclk = cdclk;
					TRACE("%s: Gen4 HPLLVCO 0x%02x / GCFGC 0x%04x "
						"select CDCLK %" B_PRIu32 " kHz\n", __func__,
						hpll, gcfgc, cdclk);
				} else {
					ERROR("%s: unable to decode Gen4 HPLLVCO 0x%02x / "
						"GCFGC 0x%04x; keeping CDCLK unknown\n",
						__func__, hpll, gcfgc);
				}
			} else {
				ERROR("%s: Gen4 graphics BAR is too small for the "
					"MCHBAR HPLL mirror; keeping CDCLK unknown\n",
					__func__);
			}
		}
	}

	if (info.shared_info->pch_info == INTEL_PCH_APL) {
		// Apollo Lake/Broxton uses the DE PLL and CDCLK_CTL divider,
		// not the Haswell/Broadwell LCPLL frequency straps.
		uint32 cdclk = 0;
		if (intel_bxt_cdclk(read32(info, BXT_DE_PLL_ENABLE),
				read32(info, BXT_DE_PLL_CTL),
				read32(info, BXT_CDCLK_CTL), &cdclk)) {
			info.shared_info->hw_cdclk = cdclk;
			TRACE("%s: BXT DE PLL selects CDCLK %" B_PRIu32
				" kHz\n", __func__, cdclk);
		} else {
			ERROR("%s: unable to decode BXT DE PLL/CDCLK state; "
				"keeping CDCLK unknown\n", __func__);
		}
	} else if (info.device_type.InGroup(INTEL_GROUP_BDW)
		|| info.device_type.InGroup(INTEL_GROUP_HAS)) {
		// Match i915's source/fuse/LCPLL priority. A failed MMIO read must
		// not be interpreted as the default 675/540 MHz selector.
		uint32 lcpll = read32(info, LCPLL_CTL);
		uint32 fuseStrap = (lcpll != 0xffffffff
			&& (lcpll & LCPLL_CD_SOURCE_FCLK) != 0)
			? 0xffffffff : read32(info, FUSE_STRAP);
		bool broadwell = info.device_type.InGroup(INTEL_GROUP_BDW);
		bool haswellULT = !broadwell
			&& (info.pci->device_id & 0xff00) == 0x0a00;
		bool haswellULX = !broadwell
			&& intel_is_haswell_ulx_device(info.pci->device_id);
		uint32 cdclk = 0;
		if (intel_hsw_bdw_cdclk(lcpll, fuseStrap, broadwell,
				haswellULT, haswellULX, &cdclk)) {
			info.shared_info->hw_cdclk = cdclk;
			TRACE("%s: %s LCPLL 0x%08" B_PRIx32
				" / fuse 0x%08" B_PRIx32 " selects CDCLK %" B_PRIu32
				" kHz%s\n", __func__, broadwell ? "Broadwell" : "Haswell",
				lcpll, fuseStrap, cdclk,
				haswellULX ? " (ULX)" : haswellULT ? " (ULT)" : "");
		} else {
			ERROR("%s: unable to validate %s LCPLL 0x%08" B_PRIx32
				" / fuse 0x%08" B_PRIx32
				"; keeping CDCLK unknown\n", __func__,
				broadwell ? "Broadwell" : "Haswell", lcpll, fuseStrap);
		}
	} else if (info.device_type.InGroup(INTEL_GROUP_SNB)
		|| info.device_type.InGroup(INTEL_GROUP_IVB)) {
		info.shared_info->hw_cdclk = 400000;
	} else if (info.device_type.InGroup(INTEL_GROUP_ILK)) {
		info.shared_info->hw_cdclk = 450000;
	}
	TRACE("%s: hw_cdclk: %" B_PRIu32 " kHz\n", __func__, info.shared_info->hw_cdclk);

	TRACE("%s: completed successfully!\n", __func__);
	return B_OK;
}


// The final device_free() runs with gLock held after the last open cookie
// is released. No new device opens can pass that lock. The HD 4600 2D path is
// CPU-only, so there is no BCS submission boundary to drain here. User
// allocations and display-plane references are checked below; uncertain
// display ownership deliberately keeps the GGTT aperture and mappings pinned.
void
intel_extreme_uninit(intel_info &info)
{
	CALLED();

	if (!info.fake_interrupts && info.shared_info->vblank_sem > 0) {
		// disable interrupt generation
		if (info.device_type.Generation() >= 8) {
			if (info.device_type.Generation() >= 11) {
				gen11_enable_global_interrupts(info, false);
			}
			gen8_enable_global_interrupts(info, false);
			interrupt_handler handler = &gen8_interrupt_handler;
			if (info.device_type.Generation() >= 11)
				handler = &gen11_interrupt_handler;
			remove_io_interrupt_handler(info.irq, handler, &info);
		} else {
			write32(info, find_reg(info, INTEL_INTERRUPT_ENABLED), 0);
			write32(info, find_reg(info, INTEL_INTERRUPT_MASK), ~0);
			remove_io_interrupt_handler(info.irq, intel_interrupt_handler, &info);
		}

		if (info.use_msi) {
			gPCI->disable_msi(info.pci->bus,
				info.pci->device, info.pci->function);
			gPCI->unconfigure_msi(info.pci->bus,
				info.pci->device, info.pci->function);
		}
	}

	for (uint32 i = 0; i < 3; i++) {
		if (info.shared_info->haswell_pipe_vblank_sem[i] >= B_OK) {
			delete_sem(info.shared_info->haswell_pipe_vblank_sem[i]);
			info.shared_info->haswell_pipe_vblank_sem[i] = B_BAD_SEM_ID;
		}
	}
	if (info.shared_info->vblank_sem >= B_OK) {
		delete_sem(info.shared_info->vblank_sem);
		info.shared_info->vblank_sem = B_BAD_SEM_ID;
	}

	// User allocations remain owned by their creating team. A team-exit
	// notification hook exists in the kernel, but it is not safe to register
	// from this driver until callback/module lifetime and mapping revocation
	// are synchronized with driver unload. Keep the aperture and registry
	// pinned while any user allocation remains.
	if (intel_is_hd4600(info)) {
		for (intel_graphics_allocation* allocation = info.graphics_allocations;
				allocation != NULL; allocation = allocation->next) {
			if (allocation->user_freeable) {
				ERROR("HD 4600 user graphics allocations remain at device "
					"teardown (owner team %" B_PRId32 "); pinning GGTT "
					"until allocation mappings can be revoked safely\n",
					allocation->owner_team);
				info.aperture_pinned = true;
				break;
			}
		}
	}

	// The primary framebuffer is a kernel-owned allocation, not a user
	// allocation. It can still be actively fetched after the accelerant closes.
	// The kernel teardown path cannot perform a pipe-qualified disable and
	// live-surface retirement, so any remaining allocation keeps the GGTT
	// mapping and backing pages pinned rather than freeing memory under scanout.
	if (info.graphics_allocations != NULL) {
		ERROR("Graphics allocations remain at device teardown; pinning GGTT "
			"until display ownership is quiescent or the device is reset\n");
		info.aperture_pinned = true;
	}

	// Display sprite buffers are also hardware-owned until the live plane
	// is proven quiescent. The kernel cannot safely perform the accelerant's
	// pipe-qualified vblank/readback retirement here, so preserve the complete
	// GGTT aperture and register/shared areas if any sprite record still owns
	// an allocation or may have armed a fetch.
	if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		bool spriteMemoryReferenced
			= info.shared_info->haswell_sprite_buffer_base != 0
			|| info.shared_info->cursor_visible
			|| info.shared_info->haswell_cursor_retirement_pending;
		for (uint32 i = 0; i < 3; i++) {
			const haswell_overlay_pipe_record& record
				= info.shared_info->haswell_overlay_pipes[i];
			if ((record.state != HASWELL_OVERLAY_PIPE_FREE
					&& record.state != HASWELL_OVERLAY_PIPE_ALLOCATED)
				|| record.buffer_base != 0
				|| record.pending_surface != 0
				|| record.retired_surface != 0) {
				spriteMemoryReferenced = true;
				break;
			}
		}
		if (spriteMemoryReferenced) {
			ERROR("Haswell sprite/cursor ownership remains at device teardown; "
				"pinning GGTT aperture and register/shared areas until "
				"reset or power-cycle\n");
			info.aperture_pinned = true;
		}
	}

	if (info.sideband_lock >= B_OK) {
		delete_sem(info.sideband_lock);
		info.sideband_lock = B_BAD_SEM_ID;
	}

	// CPU-side 2D work has no GPU command stream to stop. If display-plane
	// ownership or outstanding user allocations required pinning, retain the
	// aperture and mappings until a safe lifecycle cleanup is available.
	if (info.aperture_pinned) {
		ERROR("Haswell GGTT aperture remains pinned; retaining mappings and "
			"register/shared areas until reset or power-cycle\n");
		return;
	}

	status_t unmapStatus = gGART->unmap_aperture(info.aperture);
	if (unmapStatus != B_OK) {
		ERROR("Unable to unmap Intel GGTT aperture (%" B_PRId32
			"); retaining allocation registry and register/shared areas\n",
			unmapStatus);
		info.aperture_pinned = true;
		return;
	}

	while (info.graphics_allocations != NULL) {
		intel_graphics_allocation* allocation = info.graphics_allocations;
		info.graphics_allocations = allocation->next;
		free(allocation);
	}
	if (info.graphics_allocation_lock >= B_OK) {
		delete_sem(info.graphics_allocation_lock);
		info.graphics_allocation_lock = B_BAD_SEM_ID;
	}

	delete_area(info.registers_area);
	delete_area(info.shared_area);
}
