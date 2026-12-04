/*
 * Copyright 2006-2008, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "accelerant.h"
#include "intel_extreme.h"

#include <errno.h>
#include <unistd.h>


#undef TRACE
//#define TRACE_MEMORY
#ifdef TRACE_MEMORY
#	define TRACE(x...) _sPrintf("intel_extreme accelerant:" x)
#else
#	define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme accelerant: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


status_t
intel_free_memory_checked(addr_t base)
{
	if (base == 0)
		return B_OK;

	intel_free_graphics_memory freeMemory;
	freeMemory.magic = INTEL_PRIVATE_DATA_MAGIC;
	freeMemory.buffer_base = base;

	if (ioctl(gInfo->device, INTEL_FREE_GRAPHICS_MEMORY, &freeMemory,
			sizeof(freeMemory)) < 0) {
		return errno;
	}

	return B_OK;
}


static status_t
update_display_allocation_reference(uint32 operation, addr_t base)
{
	if (base == 0)
		return B_BAD_VALUE;

	intel_display_allocation_reference reference;
	reference.magic = INTEL_PRIVATE_DATA_MAGIC;
	reference.buffer_base = base;
	if (ioctl(gInfo->device, operation, &reference, sizeof(reference)) < 0)
		return errno;
	return B_OK;
}


status_t
intel_pin_display_allocation(addr_t base)
{
	return update_display_allocation_reference(INTEL_PIN_DISPLAY_ALLOCATION,
		base);
}


status_t
intel_unpin_display_allocation(addr_t base)
{
	return update_display_allocation_reference(INTEL_UNPIN_DISPLAY_ALLOCATION,
		base);
}


void
intel_free_memory(addr_t base)
{
	// Preserve the historical fire-and-forget API for existing callers.
	// Lifecycle-sensitive paths must use intel_free_memory_checked().
	(void)intel_free_memory_checked(base);
}


status_t
intel_allocate_memory(size_t size, uint32 flags, addr_t &base,
	uint32 alignment)
{
	intel_allocate_graphics_memory allocMemory;
	allocMemory.magic = INTEL_PRIVATE_DATA_MAGIC;
	// The ioctl ABI uses 32-bit size and alignment fields. Reject values that
	// would otherwise be silently truncated before reaching the GART allocator.
	if (size == 0 || size > 0xffffffffUL
		|| (alignment != 0 && (alignment & (alignment - 1)) != 0))
		return B_BAD_VALUE;

	allocMemory.size = (uint32)size;
	allocMemory.alignment = alignment;
	allocMemory.flags = flags;

	if (ioctl(gInfo->device, INTEL_ALLOCATE_GRAPHICS_MEMORY, &allocMemory,
			sizeof(allocMemory)) < 0)
		return errno;

	base = allocMemory.buffer_base;

	// All accelerant allocations are addressed relative to the mapped GART
	// aperture. Validate the returned range before exposing it to a caller.
	addr_t apertureBase = (addr_t)gInfo->shared_info->graphics_memory;
	uint32 apertureSize = gInfo->shared_info->graphics_memory_size;
	if (apertureBase == 0 || apertureSize == 0 || base < apertureBase) {
		intel_free_memory(base);
		base = 0;
		return B_BAD_DATA;
	}

	addr_t offset = base - apertureBase;
	if (offset > apertureSize || size > apertureSize - offset
		|| (alignment != 0 && (offset & (alignment - 1)) != 0)) {
		intel_free_memory(base);
		base = 0;
		return B_BAD_DATA;
	}

	return B_OK;
}

