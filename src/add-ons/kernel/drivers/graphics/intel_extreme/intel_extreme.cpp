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
				if (info.device_type.Generation() >= 11)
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


// Defined with the Haswell BCS teardown helpers below. A completion record is
// the only evidence that allocations referenced by a published batch are no
// longer being fetched by the blitter.
static bool haswell_bcs_completion_confirmed(const intel_info& info,
	uint64 target);


static intel_bcs_allocation*
find_bcs_allocation(intel_info& info, addr_t base)
{
	for (intel_bcs_allocation* allocation = info.bcs_allocations;
			allocation != NULL; allocation = allocation->next) {
		if (allocation->base == base)
			return allocation;
	}
	return NULL;
}


status_t
intel_free_memory(intel_info &info, addr_t base, bool userRequest)
{
	if (info.bcs_allocation_lock < B_OK)
		return B_NO_INIT;

	status_t status = acquire_sem(info.bcs_allocation_lock);
	if (status != B_OK)
		return status;

	intel_bcs_allocation** link = &info.bcs_allocations;
	while (*link != NULL && (*link)->base != base)
		link = &(*link)->next;
	if (*link == NULL) {
		release_sem(info.bcs_allocation_lock);
		return B_BAD_VALUE;
	}

	intel_bcs_allocation* allocation = *link;

	// Never return a Haswell GT2 allocation to GART while a previously
	// published BCS batch can still reference it. This check is deliberately
	// fail-closed: an absent, unstable, or stale completion record leaves the
	// allocation registered and mapped. Kernel-authenticated submission is
	// still required to close the race with a not-yet-published user batch.
	if (intel_is_hd4600(info) && allocation->last_use_sequence != 0
		&& !haswell_bcs_completion_confirmed(info,
			allocation->last_use_sequence)) {
		release_sem(info.bcs_allocation_lock);
		return B_BUSY;
	}

	if (userRequest) {
		thread_info threadInfo;
		if (!allocation->user_freeable
			|| get_thread_info(find_thread(NULL), &threadInfo) != B_OK
			|| allocation->owner_team != threadInfo.team) {
			release_sem(info.bcs_allocation_lock);
			return B_NOT_ALLOWED;
		}
	}

	status = gGART->free_memory(info.aperture, base);
	if (status == B_OK) {
		*link = allocation->next;
		free(allocation);
	}

	release_sem(info.bcs_allocation_lock);
	return status;
}


status_t
intel_allocate_memory(intel_info &info, size_t size, size_t alignment,
	uint32 flags, addr_t* _base, phys_addr_t* _physicalBase,
	bool userFreeable)
{
	if (info.bcs_allocation_lock < B_OK)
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

	intel_bcs_allocation* allocation
		= (intel_bcs_allocation*)malloc(sizeof(intel_bcs_allocation));
	if (allocation == NULL) {
		gGART->free_memory(info.aperture, base);
		return B_NO_MEMORY;
	}

	allocation->base = base;
	allocation->size = size;
	allocation->last_use_sequence = 0;
	allocation->user_freeable = userFreeable;
	allocation->owner_team = ownerTeam;

	status = acquire_sem(info.bcs_allocation_lock);
	if (status != B_OK) {
		free(allocation);
		gGART->free_memory(info.aperture, base);
		return status;
	}

	allocation->next = info.bcs_allocations;
	info.bcs_allocations = allocation;
	release_sem(info.bcs_allocation_lock);

	*_base = base;
	return B_OK;
}


status_t
publish_bcs_allocation_use(intel_info& info, uint64 sequence)
{
	status_t status = acquire_sem(info.bcs_allocation_lock);
	if (status != B_OK)
		return status;

	// The command stream can reference any live GGTT allocation, not only
	// the current framebuffer. First prove that the ring and completion
	// record themselves are still registered and in range, then conservatively
	// stamp the entire registry so no possible source/destination allocation
	// can be recycled before this sequence completes.
	intel_shared_info& shared = *info.shared_info;
	addr_t ringBase = (addr_t)shared.blitter_ring_buffer.base;
	uint32 syncOffset = shared.blitter_sync_page_offset;
	bool syncOffsetValid = shared.graphics_memory != NULL
		&& shared.graphics_memory_size >= 8
		&& syncOffset != 0 && syncOffset <= UINT32_MAX - 8
		&& syncOffset <= shared.graphics_memory_size - 8
		&& intel_haswell_bcs_fence_address_valid(syncOffset)
		&& (addr_t)syncOffset <= (addr_t)-1 - info.aperture_base;
	addr_t syncBase = syncOffsetValid
		? info.aperture_base + syncOffset : 0;
	intel_bcs_allocation* ringAllocation
		= find_bcs_allocation(info, ringBase);
	intel_bcs_allocation* syncAllocation
		= find_bcs_allocation(info, syncBase);
	bool ringOffsetValid = ringBase >= info.aperture_base
		&& (addr_t)shared.blitter_ring_buffer.offset
			== ringBase - info.aperture_base
		&& shared.blitter_ring_buffer.offset <= shared.graphics_memory_size
		&& shared.blitter_ring_buffer.size
			<= shared.graphics_memory_size - shared.blitter_ring_buffer.offset;
	addr_t frameBufferBase = (addr_t)shared.frame_buffer;
	intel_bcs_allocation* frameBufferAllocation = frameBufferBase != 0
		? find_bcs_allocation(info, frameBufferBase) : NULL;
	bool frameBufferOffsetValid = frameBufferBase == 0
		|| (frameBufferBase >= info.aperture_base
			&& frameBufferBase - info.aperture_base
				== shared.frame_buffer_offset);
	uint64 frameBufferRequired = (uint64)shared.bytes_per_row
		* shared.current_mode.virtual_height;

	if (info.bcs_allocations == NULL || ringBase == 0
		|| shared.blitter_ring_buffer.size == 0 || !ringOffsetValid
		|| !syncOffsetValid || syncBase == 0 || ringAllocation == NULL
		|| syncAllocation == NULL
		|| ringAllocation->size < shared.blitter_ring_buffer.size
		|| syncAllocation->size < 8
		|| !frameBufferOffsetValid
		|| (frameBufferBase != 0 && (frameBufferAllocation == NULL
			|| frameBufferRequired > frameBufferAllocation->size))) {
		release_sem(info.bcs_allocation_lock);
		return B_BAD_DATA;
	}

	for (intel_bcs_allocation* allocation = info.bcs_allocations;
			allocation != NULL; allocation = allocation->next) {
		allocation->last_use_sequence = sequence;
	}

	release_sem(info.bcs_allocation_lock);
	return B_OK;
}

status_t
get_bcs_allocation_retirement_sequence(intel_info& info, addr_t base,
	uint64* _sequence)
{
	status_t status = acquire_sem(info.bcs_allocation_lock);
	if (status != B_OK)
		return status;

	intel_bcs_allocation* allocation = find_bcs_allocation(info, base);
	if (allocation == NULL) {
		status = B_BAD_VALUE;
	} else {
		*_sequence = allocation->last_use_sequence;
		status = B_OK;
	}

	release_sem(info.bcs_allocation_lock);
	return status;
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


status_t
intel_extreme_init(intel_info &info)
{
	CALLED();
	// Do not remap/reuse storage whose prior BCS execution state is unknown.
	if (info.aperture_pinned)
		return B_BUSY;

	info.bcs_submitted_sequence = 0;
	info.bcs_sequence_untrusted = false;
	info.bcs_allocations = NULL;
	info.bcs_allocation_lock = B_BAD_SEM_ID;

	info.aperture = gGART->map_aperture(info.pci->bus, info.pci->device,
		info.pci->function, 0, &info.aperture_base);
	if (info.aperture < B_OK) {
		ERROR("error: could not map GART aperture! (%s)\n",
			strerror(info.aperture));
		return info.aperture;
	}

	info.bcs_allocation_lock = create_sem(1,
		"intel extreme BCS allocation registry");
	if (info.bcs_allocation_lock < B_OK) {
		unmap_aperture_after_init_failure(info);
		return info.bcs_allocation_lock;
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
		delete_sem(info.bcs_allocation_lock);
		info.bcs_allocation_lock = B_BAD_SEM_ID;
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
		delete_sem(info.bcs_allocation_lock);
		info.bcs_allocation_lock = B_BAD_SEM_ID;
		return info.registers_area;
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

	// Everything in the display PRM gets +0x180000
	if (info.device_type.InGroup(INTEL_GROUP_VLV) || info.device_type.InGroup(INTEL_GROUP_CHV)) {
		// "I nearly got violent with the hw guys when they told me..."
		blocks[REGISTER_BLOCK(REGS_SOUTH_SHARED)] += VLV_DISPLAY_BASE;
		blocks[REGISTER_BLOCK(REGS_SOUTH_TRANSCODER_PORT)] += VLV_DISPLAY_BASE;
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

	// Initialize the shared BCS completion state before allocating its
	// backing page below.
	info.shared_info->blitter_sync_page_offset = 0;
	info.shared_info->blitter_sync_page_allocated = false;
	info.shared_info->blitter_ring_failed = false;
	info.shared_info->blitter_sync_sequence = 0;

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

	// This BCS ring/fence path is qualified only for HD Graphics 4600.
	if (intel_is_hd4600(info)) {
		ring_buffer &blitter = info.shared_info->blitter_ring_buffer;
		blitter.base = NULL;
		blitter.register_base = 0;
		blitter.offset = 0;
		blitter.size = 0;
		blitter.position = 0;
		blitter.space_left = 0;
		if (intel_allocate_memory(info, 16 * B_PAGE_SIZE, 0, 0,
				(addr_t*)&blitter.base) == B_OK) {
			blitter.register_base = INTEL_BLITTER_RING_BUFFER;
			blitter.size = 16 * B_PAGE_SIZE;
			blitter.offset = (addr_t)blitter.base - info.aperture_base;

			// One MI_FLUSH_DW QWord post-sync write publishes the 64-bit
			// sequence to one QWord-aligned GGTT slot. Keep this
			// page for the lifetime of the aperture mapping.
			addr_t syncPageBase = 0;
			status_t syncStatus = intel_allocate_memory(info, B_PAGE_SIZE,
				B_PAGE_SIZE, 0, &syncPageBase);
			bool syncPageValid = false;
			uint32 syncPageOffset = 0;
			if (syncStatus == B_OK && syncPageBase >= info.aperture_base) {
				addr_t offset = syncPageBase - info.aperture_base;
				syncPageValid = offset <= UINT32_MAX - 8
					&& intel_haswell_bcs_fence_address_valid(
						(uint32)offset);
				if (syncPageValid)
					syncPageOffset = (uint32)offset;
			}

			if (syncPageValid) {
				info.shared_info->blitter_sync_page_offset = syncPageOffset;
				info.shared_info->blitter_sync_page_allocated = true;
				info.shared_info->blitter_sync_sequence = 0;
				// Initialize both DWORDs of the single QWord completion token.
				volatile uint32* syncWords
					= (volatile uint32*)syncPageBase;
				syncWords[0] = 0;
				syncWords[1] = 0;
				// Drain the write-combining buffer before the BCS can
				// publish completion values into this page.
				int32 memoryBarrier = 0;
				atomic_add(&memoryBarrier, 0);
			} else {
				if (syncStatus == B_OK)
					intel_free_memory(info, syncPageBase);
				// The ring and fence record are a single capability. Do not
				// retain the ring if its completion storage is unavailable.
				intel_free_memory(info, (addr_t)blitter.base);
				blitter.base = NULL;
				blitter.register_base = 0;
				blitter.size = 0;
				blitter.offset = 0;
			}
		}
	}

	// Enable clock gating
	intel_en_gating(info);

	// Enable automatic gpu downclocking if we can to save power
	intel_en_downclock(info);

	// no errors, so keep areas and mappings
	sharedCreator.Detach();
	mmioMapper.Detach();

	aperture_info apertureInfo;
	gGART->get_aperture_info(info.aperture, &apertureInfo);

	info.shared_info->registers_area = info.registers_area;
	info.shared_info->graphics_memory = (uint8*)info.aperture_base;
	info.shared_info->physical_graphics_memory = apertureInfo.physical_base;
	info.shared_info->graphics_memory_size = apertureInfo.size;
	info.shared_info->frame_buffer = 0;
	info.shared_info->dpms_mode = B_DPMS_ON;
	info.shared_info->min_brightness = 2;
	info.shared_info->internal_crt_support = true;
	info.shared_info->pch_info = info.pch_info;
	info.shared_info->device_type = info.device_type;
	info.shared_info->haswell_hd4600 = info.pci != NULL
		&& info.pci->vendor_id == 0x8086 && info.pci->device_id == 0x0412;

	// Pull VBIOS info for later use
	info.shared_info->got_vbt = parse_vbt_from_bios(info.shared_info);

	/* at least 855gm can't drive more than one head at time */
	if (info.device_type.InFamily(INTEL_FAMILY_8xx))
		info.shared_info->single_head_locked = 1;

	if (info.device_type.InFamily(INTEL_FAMILY_SER5)) {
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
	if (hardwareCursor) {
		bool haswellCursor = info.device_type.InGroup(INTEL_GROUP_HAS);
		// Haswell needs 16KiB of ARGB pixels plus two guard PTEs. Reserve
		// another 64KiB so a 64KiB-aligned GGTT subrange can be selected
		// even when the aperture's virtual base has a nonzero 64KiB phase.
		size_t cursorSize = haswellCursor
			? 64 * 1024 + 6 * B_PAGE_SIZE : B_PAGE_SIZE;
		uint32 cursorFlags = haswellCursor
			? B_APERTURE_NON_RESERVED : B_APERTURE_NEED_PHYSICAL;
		addr_t cursorAllocationBase = 0;
		status_t cursorStatus = intel_allocate_memory(info, cursorSize,
			B_PAGE_SIZE, cursorFlags, &cursorAllocationBase,
			&info.shared_info->physical_cursor_memory);
		if (cursorStatus == B_OK) {
			if (haswellCursor) {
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
					if (padding + 6 * B_PAGE_SIZE <= cursorSize
						&& cursorOffset <= UINT32_MAX
						&& cursorOffset + 6 * B_PAGE_SIZE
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
			} else {
				info.shared_info->cursor_memory
					= (uint8*)cursorAllocationBase;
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

	if (hasPCH) {
		if (info.device_type.Generation() == 5) {
			info.shared_info->fdi_link_frequency = (read32(info, FDI_PLL_BIOS_0)
				& FDI_PLL_FB_CLOCK_MASK) + 2;
			info.shared_info->fdi_link_frequency *= 100;
		} else {
			info.shared_info->fdi_link_frequency = 2700;
		}
		if (info.shared_info->pch_info >= INTEL_PCH_CNP) {
			// TODO read/write info.shared_info->hraw_clock
		} else {
			info.shared_info->hraw_clock = (read32(info, PCH_RAWCLK_FREQ)
				& RAWCLK_FREQ_MASK) * 1000;
			TRACE("%s: rawclk rate: %" B_PRIu32 " kHz\n", __func__, info.shared_info->hraw_clock);
		}
	} else {
		// TODO read info.shared_info->hraw_clock
		info.shared_info->fdi_link_frequency = 0;
	}

	if (info.device_type.InGroup(INTEL_GROUP_BDW)) {
		uint32 lcpll = read32(info, LCPLL_CTL);
		if ((lcpll & LCPLL_CD_SOURCE_FCLK) != 0)
			info.shared_info->hw_cdclk = 800000;
		else if ((read32(info, FUSE_STRAP) & HSW_CDCLK_LIMIT) != 0)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_450)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_54O_BDW)
			info.shared_info->hw_cdclk = 540000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_337_5_BDW)
			info.shared_info->hw_cdclk = 337500;
		else
			info.shared_info->hw_cdclk = 675000;
	} else if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		uint32 lcpll = read32(info, LCPLL_CTL);
		if ((lcpll & LCPLL_CD_SOURCE_FCLK) != 0)
			info.shared_info->hw_cdclk = 800000;
		else if ((read32(info, FUSE_STRAP) & HSW_CDCLK_LIMIT) != 0)
			info.shared_info->hw_cdclk = 450000;
		else if ((lcpll & LCPLL_CLK_FREQ_MASK) == LCPLL_CLK_FREQ_450)
			info.shared_info->hw_cdclk = 450000;
		/* ULT type is missing
		else if (IS_ULT)
			info.shared_info->hw_cdclk = 337500;
		*/
		else
			info.shared_info->hw_cdclk = 540000;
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


static bool haswell_bcs_completion_confirmed(const intel_info& info,
	uint64 target);


// The final device_free() runs with gLock held after the last open cookie
// is released. No new device opens can pass that lock, and the device lifetime
// is ending, so the accelerant's engine_lock is deliberately not touched here.
// Snapshot once and wait for that exact submission boundary while the GGTT
// completion page is still mapped; timeout leaves the entire aperture pinned.
// Stop the Haswell BCS parser using its documented Stop Ring handshake.
// This only establishes parser/ring idleness; it is never used as a substitute
// for the MI_FLUSH_DW completion record when deciding whether memory is safe.
static bool
stop_haswell_bcs_ring(const intel_info& info)
{
	// MI_MODE uses upper-half write masks. Set only Stop Ring (bit 8);
	// Ring Idle (bit 9) is read-only and must not be written.
	write32(info, INTEL_BCS_MI_MODE,
		INTEL_BCS_MI_MODE_STOP_RING_MASK | INTEL_BCS_MI_MODE_STOP_RING);
	(void)read32(info, INTEL_BCS_MI_MODE);

	bigtime_t deadline = system_time() + 1000000;
	while (system_time() < deadline) {
		if ((read32(info, INTEL_BCS_MI_MODE)
				& INTEL_BCS_MI_MODE_RING_IDLE) != 0) {
			return true;
		}
		snooze(50);
	}

	return (read32(info, INTEL_BCS_MI_MODE)
		& INTEL_BCS_MI_MODE_RING_IDLE) != 0;
}


static bool
wait_for_haswell_bcs_completion(const intel_info& info)
{
	if (info.bcs_sequence_untrusted)
		return false;

	const uint64 target = info.bcs_submitted_sequence;
	if (target == 0)
		return true;

	bigtime_t deadline = system_time() + 1000000;
	while (system_time() < deadline) {
		if (haswell_bcs_completion_confirmed(info, target))
			return true;
		snooze(50);
	}

	return haswell_bcs_completion_confirmed(info, target);
}


// The hardware writes the completion token as one QWord. Only this post-sync
// record proves that all commands
// before the target sequence have completed. Ring disable/HEAD==TAIL do
// not provide this guarantee.
static bool
haswell_bcs_completion_confirmed(const intel_info& info, uint64 target)
{
	const intel_shared_info& shared = *info.shared_info;
	if (!shared.blitter_sync_page_allocated
		|| shared.graphics_memory == NULL
		|| shared.graphics_memory_size < 8
		|| shared.blitter_sync_page_offset > shared.graphics_memory_size - 8) {
		return false;
	}

	if (target == 0)
		return true;

	volatile const uint32* words = (volatile const uint32*)(
		shared.graphics_memory + shared.blitter_sync_page_offset);
	for (uint32 attempt = 0; attempt < 8; attempt++) {
		uint32 highBefore = words[1];
		uint32 low = words[0];
		uint32 highAfter = words[1];
		if (highBefore != highAfter)
			continue;

		uint64 completed = ((uint64)highAfter << 32) | low;
		return completed >= target;
	}

	// An unstable/torn sample is uncertainty, never permission to free.
	return false;
}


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

	// User allocations are currently owned by their creating team, but this
	// driver has no team-death callback and no per-allocation user mapping
	// revocation path yet. Do not unmap the aperture or discard the registry
	// while any such allocation remains: doing so would turn a stale user
	// mapping/handle into a possible use-after-free on a later device open.
	// This is an intentional fail-closed pin until team-exit cleanup is wired
	// through a supported kernel lifecycle API.
	if (intel_is_hd4600(info)) {
		for (intel_bcs_allocation* allocation = info.bcs_allocations;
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

	// Display sprite buffers are also hardware-owned until the live plane
	// is proven quiescent. The kernel cannot safely perform the accelerant's
	// pipe-qualified vblank/readback retirement here, so preserve the complete
	// GGTT aperture and register/shared areas if any sprite record still owns
	// an allocation or may have armed a fetch.
	if (info.device_type.InGroup(INTEL_GROUP_HAS)) {
		bool spriteMemoryReferenced
			= info.shared_info->haswell_sprite_buffer_base != 0;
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
			ERROR("Haswell sprite ownership remains at device teardown; "
				"pinning GGTT aperture and register/shared areas until "
				"reset or power-cycle\n");
			info.aperture_pinned = true;
		}
	}

	// Disabling BCS is not proof that already-issued commands completed.
	// If the post-sync record cannot prove completion, pin the entire GGTT
	// aperture and its mappings. Do not recycle any allocation it contains.
	if (info.device_type.InGroup(INTEL_GROUP_HAS)
		&& info.shared_info->blitter_ring_buffer.register_base != 0) {
		bool completed = wait_for_haswell_bcs_completion(info);
		bool ringIdle = stop_haswell_bcs_ring(info);
		if (!ringIdle) {
			ERROR("Haswell BCS parser did not report Ring Idle after Stop Ring; "
				"leaving ring enabled and pinning GGTT aperture and mappings\n");
			info.aperture_pinned = true;
			return;
		}

		// Stop Ring + Ring Idle proves the parser is quiescent. Disable the
		// ring only after that handshake; completion still independently
		// decides whether any referenced GGTT allocation may be recycled.
		uint32 control = INTEL_BLITTER_RING_BUFFER + RING_BUFFER_CONTROL;
		write32(info, control, 0);
		uint32 controlReadback = read32(info, control);
		bool ringDisabled
			= (controlReadback & INTEL_RING_BUFFER_ENABLED) == 0;
		if (!completed || !ringDisabled) {
			ERROR("Haswell BCS teardown is not proven safe (completion=%d, "
				"ringIdle=%d, ringDisabled=%d); pinning GGTT aperture and "
				"shared/register areas until reset or power-cycle\n",
				completed, ringIdle, ringDisabled);
			info.aperture_pinned = true;
			return;
		}
	}

	// BCS has now been stopped (or its unconfirmed state returned above).
	// If sprite ownership required pinning, retain the aperture and areas too.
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

	while (info.bcs_allocations != NULL) {
		intel_bcs_allocation* allocation = info.bcs_allocations;
		info.bcs_allocations = allocation->next;
		free(allocation);
	}
	if (info.bcs_allocation_lock >= B_OK) {
		delete_sem(info.bcs_allocation_lock);
		info.bcs_allocation_lock = B_BAD_SEM_ID;
	}

	delete_area(info.registers_area);
	delete_area(info.shared_area);
}
