/*
 * Copyright 2006-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "driver.h"
#include "device.h"
#include "intel_extreme.h"
#include "utility.h"

#include <OS.h>
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <SupportDefs.h>
#include <graphic_driver.h>
#include <image.h>

#include <stdlib.h>
#include <string.h>


#define DEBUG_COMMANDS

#define TRACE_DEVICE
#ifdef TRACE_DEVICE
#	define TRACE(x...) dprintf("intel_extreme: " x)
#else
#	define TRACE(x) ;
#endif

#define ERROR(x...) dprintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


/* device hooks prototypes */

static status_t device_open(const char* name, uint32 flags, void** _cookie);
static status_t device_close(void* data);
static status_t device_free(void* data);
static status_t device_ioctl(void* data, uint32 opcode, void* buffer,
	size_t length);
static status_t device_read(void* data, off_t offset, void* buffer,
	size_t* length);
static status_t device_write(void* data, off_t offset, const void* buffer,
	size_t* length);


device_hooks gDeviceHooks = {
	device_open,
	device_close,
	device_free,
	device_ioctl,
	device_read,
	device_write,
	NULL,
	NULL,
	NULL,
	NULL
};


#ifdef DEBUG_COMMANDS
static int
getset_register(int argc, char** argv)
{
	if (argc < 2 || argc > 3) {
		kprintf("usage: %s <register> [set-to-value]\n", argv[0]);
		return 0;
	}

	uint32 reg = parse_expression(argv[1]);
	uint32 value = 0;
	bool set = argc == 3;
	if (set)
		value = parse_expression(argv[2]);

	kprintf("intel_extreme register %#" B_PRIx32 "\n", reg);

	intel_info &info = *gDeviceInfo[0];
	uint32 oldValue = read32(info, reg);

	kprintf("  %svalue: %#" B_PRIx32 " (%" B_PRIu32 ")\n", set ? "old " : "",
		oldValue, oldValue);

	if (set) {
		write32(info, reg, value);

		value = read32(info, reg);
		kprintf("  new value: %#" B_PRIx32 " (%" B_PRIu32 ")\n", value, value);
	}

	return 0;
}


static int
dump_pipe_info(int argc, char** argv)
{
	int pipeOffset = 0;

	if (argc > 2) {
		kprintf("usage: %s [pipe index]\n", argv[0]);
		return 0;
	}

	if (argc > 1) {
		uint32 pipe = parse_expression(argv[1]);
		if (pipe != 0)
			pipeOffset = INTEL_DISPLAY_OFFSET; // Use pipe B if requested
	}

	intel_info &info = *gDeviceInfo[0];
	uint32 value;

	kprintf("intel_extreme pipe configuration:\n");

	value = read32(info, INTEL_DISPLAY_A_HTOTAL + pipeOffset);
	kprintf("  HTOTAL start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_HBLANK + pipeOffset);
	kprintf("  HBLANK start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_HSYNC + pipeOffset);
	kprintf("  HSYNC start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_VTOTAL + pipeOffset);
	kprintf("  VTOTAL start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_VBLANK + pipeOffset);
	kprintf("  VBLANK start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_VSYNC + pipeOffset);
	kprintf("  VSYNC start %" B_PRIu32 " end %" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);
	value = read32(info, INTEL_DISPLAY_A_PIPE_SIZE + pipeOffset);
	kprintf("  SIZE %" B_PRIu32 "x%" B_PRIu32 "\n",
		(value & 0xFFFF) + 1, (value >> 16) + 1);

	if (info.pch_info != INTEL_PCH_NONE) {
		kprintf("intel_extreme transcoder configuration:\n");

		value = read32(info, INTEL_TRANSCODER_A_HTOTAL + pipeOffset);
		kprintf("  HTOTAL start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_HBLANK + pipeOffset);
		kprintf("  HBLANK start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_HSYNC + pipeOffset);
		kprintf("  HSYNC start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_VTOTAL + pipeOffset);
		kprintf("  VTOTAL start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_VBLANK + pipeOffset);
		kprintf("  VBLANK start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_VSYNC + pipeOffset);
		kprintf("  VSYNC start %" B_PRIu32 " end %" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
		value = read32(info, INTEL_TRANSCODER_A_IMAGE_SIZE + pipeOffset);
		kprintf("  SIZE %" B_PRIu32 "x%" B_PRIu32 "\n",
			(value & 0xFFFF) + 1, (value >> 16) + 1);
	}

	kprintf("intel_extreme display plane configuration:\n");

	value = read32(info, INTEL_DISPLAY_A_CONTROL + pipeOffset);
	kprintf("  CONTROL: %" B_PRIx32 "\n", value);
	value = read32(info, INTEL_DISPLAY_A_BASE + pipeOffset);
	kprintf("  BASE: %" B_PRIx32 "\n", value);
	value = read32(info, INTEL_DISPLAY_A_BYTES_PER_ROW + pipeOffset);
	kprintf("  BYTES_PER_ROW: %" B_PRIx32 "\n", value);
	value = read32(info, INTEL_DISPLAY_A_SURFACE + pipeOffset);
	kprintf("  SURFACE: %" B_PRIx32 "\n", value);

	return 0;
}

#endif	// DEBUG_COMMANDS


//	#pragma mark - Device Hooks


static status_t
device_open(const char* name, uint32 /*flags*/, void** _cookie)
{
	CALLED();
	int32 id;

	// find accessed device
	{
		char* thisName;

		// search for device name
		for (id = 0; (thisName = gDeviceNames[id]) != NULL; id++) {
			if (!strcmp(name, thisName))
				break;
		}
		if (!thisName)
			return B_BAD_VALUE;
	}

	intel_info* info = gDeviceInfo[id];

	mutex_lock(&gLock);

	if (info->open_count == 0) {
		// This device hasn't been initialized yet, so we
		// allocate needed resources and initialize the structure
		info->init_status = intel_extreme_init(*info);
		if (info->init_status == B_OK) {
#ifdef DEBUG_COMMANDS
			add_debugger_command("ie_reg", getset_register,
				"dumps or sets the specified intel_extreme register");
			add_debugger_command("ie_pipe", dump_pipe_info,
				"show pipe configuration information");
#endif
		}
	}

	if (info->init_status == B_OK) {
		info->open_count++;
		*_cookie = info;
	} else
		ERROR("%s: initialization failed!\n", __func__);

	mutex_unlock(&gLock);

	return info->init_status;
}


static status_t
device_close(void* /*data*/)
{
	CALLED();
	return B_OK;
}


static status_t
device_free(void* data)
{
	struct intel_info* info = (intel_info*)data;

	mutex_lock(&gLock);

	if (info->open_count-- == 1) {
		// release info structure
		info->init_status = B_NO_INIT;
		intel_extreme_uninit(*info);

#ifdef DEBUG_COMMANDS
		remove_debugger_command("ie_reg", getset_register);
		remove_debugger_command("ie_pipe", dump_pipe_info);
#endif
	}

	mutex_unlock(&gLock);
	return B_OK;
}


// Called with the shared engine lock held. Snapshotting the sequence and
// waiting while holding that lock prevents a new BCS submission from racing
// the free operation. The hardware-written post-sync page, not ring pointers,
// is the completion authority.
static status_t
wait_for_haswell_bcs_retirement(intel_info& info, addr_t base)
{
	intel_shared_info& shared = *info.shared_info;
	if (!intel_is_hd4600(info))
		return B_OK;
	mutex_lock(&gLock);
	bool sequenceUntrusted = info.bcs_sequence_untrusted;
	mutex_unlock(&gLock);
	if (sequenceUntrusted)
		return B_NOT_ALLOWED;

	if (!shared.blitter_sync_page_allocated
		|| shared.graphics_memory == NULL
		|| shared.graphics_memory_size < 8
		|| shared.blitter_sync_page_offset > shared.graphics_memory_size - 8) {
		return B_NOT_SUPPORTED;
	}

	uint64 target = 0;
	status_t lookupStatus = get_bcs_allocation_retirement_sequence(info,
		base, &target);
	if (lookupStatus != B_OK)
		return lookupStatus;
	if (target == 0)
		return B_OK;

	volatile const uint32* words = (volatile const uint32*)(
		shared.graphics_memory + shared.blitter_sync_page_offset);
	bigtime_t deadline = system_time() + 1000000;

	while (system_time() < deadline) {
		uint32 highBefore = words[1];
		uint32 low = words[0];
		uint32 highAfter = words[1];
		if (highBefore == highAfter) {
			uint64 completed = ((uint64)highAfter << 32) | low;
			if (completed >= target)
				return B_OK;
		}
		snooze(50);
	}

	ERROR("Haswell BCS fence did not retire before graphics-memory free; "
		"allocation remains pinned\n");
	return B_TIMED_OUT;
}


static status_t
device_ioctl(void* data, uint32 op, void* buffer, size_t bufferLength)
{
	struct intel_info* info = (intel_info*)data;

	switch (op) {
		case B_GET_ACCELERANT_SIGNATURE:
			TRACE("accelerant: %s\n", INTEL_ACCELERANT_NAME);
			if (user_strlcpy((char*)buffer, INTEL_ACCELERANT_NAME,
					bufferLength) < B_OK)
				return B_BAD_ADDRESS;
			return B_OK;

		// needed to share data between kernel and accelerant
		case INTEL_GET_PRIVATE_DATA:
		{
			if (bufferLength < sizeof(intel_get_private_data))
				return B_BAD_VALUE;

			intel_get_private_data data;
			if (user_memcpy(&data, buffer, sizeof(intel_get_private_data)) < B_OK)
				return B_BAD_ADDRESS;

			if (data.magic == INTEL_PRIVATE_DATA_MAGIC) {
				data.shared_info_area = info->shared_area;
				return user_memcpy(buffer, &data,
					sizeof(intel_get_private_data));
			}
			break;
		}

		// needed for cloning
		case INTEL_GET_DEVICE_NAME:
			if (user_strlcpy((char* )buffer, gDeviceNames[info->id],
					bufferLength) < B_OK)
				return B_BAD_ADDRESS;
			return B_OK;

		// graphics mem manager
		case INTEL_ALLOCATE_GRAPHICS_MEMORY:
		{
			if (bufferLength < sizeof(intel_allocate_graphics_memory))
				return B_BAD_VALUE;

			intel_allocate_graphics_memory allocMemory;
			if (user_memcpy(&allocMemory, buffer,
					sizeof(intel_allocate_graphics_memory)) < B_OK)
				return B_BAD_ADDRESS;

			if (allocMemory.magic != INTEL_PRIVATE_DATA_MAGIC)
				return B_BAD_VALUE;

			status_t status = intel_allocate_memory(*info, allocMemory.size,
				allocMemory.alignment, allocMemory.flags,
				&allocMemory.buffer_base, NULL, true);
			if (status == B_OK) {
				// Copying the allocated base back to userspace can fail after
				// the GART allocation has succeeded. Since the address has not
				// been exposed, it cannot have been submitted to BCS; roll it
				// back immediately instead of leaking an unreachable range.
				if (user_memcpy(buffer, &allocMemory,
						sizeof(intel_allocate_graphics_memory)) < B_OK) {
					status_t freeStatus = intel_free_memory(*info,
						allocMemory.buffer_base);
					if (freeStatus != B_OK) {
						ERROR("Unable to roll back unreported graphics allocation "
							"at %p; retaining it\n",
							(void*)allocMemory.buffer_base);
					}
					return B_BAD_ADDRESS;
				}
			}
			return status;
		}

		case INTEL_FREE_GRAPHICS_MEMORY:
		{
			if (bufferLength < sizeof(intel_free_graphics_memory))
				return B_BAD_VALUE;

			intel_free_graphics_memory freeMemory;
			if (user_memcpy(&freeMemory, buffer,
					sizeof(intel_free_graphics_memory)) < B_OK)
				return B_BAD_ADDRESS;

			if (freeMemory.magic != INTEL_PRIVATE_DATA_MAGIC)
				return B_BAD_VALUE;

			// Serialize retirement against every BCS submitter. The sequence
			// sampled by the fence wait is therefore the last possible use of
			// this allocation before the allocator can recycle its GGTT range.
			if (info->device_type.InGroup(INTEL_GROUP_HAS)
				&& !intel_is_hd4600(*info)) {
				status_t lockStatus = acquire_lock(
					&info->shared_info->engine_lock);
				if (lockStatus != B_OK)
					return lockStatus;

				// QueueCommands holds the BCS ring lock from command writes
				// through tail publication and kernel sequence publication.
				// Take that same lock before sampling the retirement sequence
				// so no already-in-progress batch can appear after our fence.
				lockStatus = acquire_lock(
					&info->shared_info->blitter_ring_buffer.lock);
				if (lockStatus != B_OK) {
					release_lock(&info->shared_info->engine_lock);
					return lockStatus;
				}

				status_t fenceStatus
					= wait_for_haswell_bcs_retirement(*info, freeMemory.buffer_base);
				if (fenceStatus == B_OK)
					fenceStatus = intel_free_memory(*info,
						freeMemory.buffer_base, true);

				release_lock(&info->shared_info->blitter_ring_buffer.lock);
				release_lock(&info->shared_info->engine_lock);
				return fenceStatus;
			}

			return intel_free_memory(*info, freeMemory.buffer_base, true);
		}

		case INTEL_PUBLISH_BCS_SEQUENCE:
		{
			// The HD 4600 driver no longer exposes a BCS submission path.
			// Reject legacy sequence publication rather than maintaining a
			// userspace-controlled completion/lifetime accounting channel.
			if (intel_is_hd4600(*info))
				return B_NOT_SUPPORTED;

			if (bufferLength < sizeof(intel_publish_bcs_sequence)) {
				// Publication is mandatory before the ring tail is exposed.
				// A malformed request invalidates the sequence stream and
				// forces later retirement/teardown to fail closed.
				mutex_lock(&gLock);
				info->bcs_sequence_untrusted = true;
				mutex_unlock(&gLock);
				return B_BAD_VALUE;
			}

			intel_publish_bcs_sequence publish;
			if (user_memcpy(&publish, buffer, sizeof(publish)) < B_OK) {
				mutex_lock(&gLock);
				info->bcs_sequence_untrusted = true;
				mutex_unlock(&gLock);
				return B_BAD_ADDRESS;
			}
			if (publish.magic != INTEL_PRIVATE_DATA_MAGIC) {
				mutex_lock(&gLock);
				info->bcs_sequence_untrusted = true;
				mutex_unlock(&gLock);
				return B_BAD_VALUE;
			}
			if (!intel_is_hd4600(*info))
				return B_NOT_SUPPORTED;
			// The BCS ring lock serializes cooperative in-tree publishers.
			// Requiring the exact next value prevents lowering or skipping the
			// kernel high-water mark, but this ioctl does not authenticate the
			// command batch or prove that its completion packet is immutable.
			// Treat this as lifetime accounting for the trusted accelerant, not
			// as a hostile-client-safe submission or fence capability.
			mutex_lock(&gLock);
			if (publish.sequence == 0
				|| publish.sequence != info->bcs_submitted_sequence + 1) {
				info->bcs_sequence_untrusted = true;
				mutex_unlock(&gLock);
				ERROR("rejecting non-monotonic BCS sequence publication\n");
				return B_BAD_VALUE;
			}
			status_t allocationUseStatus
				= publish_bcs_allocation_use(*info, publish.sequence);
			if (allocationUseStatus != B_OK) {
				// The ring tail is already visible to hardware. If allocation
				// lifetime publication fails, permanently distrust the sequence
				// stream and make all subsequent retirement fail closed.
				info->bcs_sequence_untrusted = true;
				mutex_unlock(&gLock);
				return B_NOT_ALLOWED;
			}
			info->bcs_submitted_sequence = publish.sequence;
			mutex_unlock(&gLock);
			return B_OK;
		}

		case INTEL_GET_BRIGHTNESS_LEGACY:
		case INTEL_SET_BRIGHTNESS_LEGACY:
		{
			intel_brightness_legacy brightnessLegacy;
			if (user_memcpy(&brightnessLegacy, buffer,
					sizeof(brightnessLegacy)) < B_OK)
				return B_BAD_ADDRESS;

			if (brightnessLegacy.magic != INTEL_PRIVATE_DATA_MAGIC)
				break;
			if (op == INTEL_GET_BRIGHTNESS_LEGACY) {
				brightnessLegacy.lpc = get_pci_config(info->pci, LEGACY_BACKLIGHT_BRIGHTNESS, 1);
				// copy result
				if (user_memcpy(buffer, &brightnessLegacy, sizeof(brightnessLegacy)) < B_OK)
					return B_BAD_ADDRESS;
			} else {
				set_pci_config(info->pci, LEGACY_BACKLIGHT_BRIGHTNESS, 1, brightnessLegacy.lpc);
			}
			return B_OK;
		}

		default:
			ERROR("ioctl() unknown message %" B_PRIu32 " (length = %"
				B_PRIuSIZE ")\n", op, bufferLength);
			break;
	}

	return B_DEV_INVALID_IOCTL;
}


static status_t
device_read(void* /*data*/, off_t /*pos*/, void* /*buffer*/, size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
device_write(void* /*data*/, off_t /*pos*/, const void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}

