/*
 * Copyright 2006-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *
 * The phase coefficient computation was taken from the X driver written by
 * Alan Hourihane and David Dawes.
 */


#include "accelerant.h"
#include "accelerant_protos.h"
#include "commands.h"
#include "haswell_sprite_format.h"

#include <Debug.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <AGP.h>


#undef TRACE
//#define TRACE_OVERLAY
#ifdef TRACE_OVERLAY
#	define TRACE(x...) _sPrintf("intel_extreme: " x)
#else
#	define TRACE(x...)
#endif

#define ERROR(x...) _sPrintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


#define NUM_HORIZONTAL_TAPS		5
#define NUM_VERTICAL_TAPS		3
#define NUM_HORIZONTAL_UV_TAPS	3
#define NUM_VERTICAL_UV_TAPS	3
#define NUM_PHASES				17
#define MAX_TAPS				5

struct phase_coefficient {
	uint8	sign;
	uint8	exponent;
	uint16	mantissa;
};


/*!	Splits the coefficient floating point value into the 3 components
	sign, mantissa, and exponent.
*/
static bool
split_coefficient(double &coefficient, int32 mantissaSize,
	phase_coefficient &splitCoefficient)
{
	double absCoefficient = fabs(coefficient);

	int sign;
	if (coefficient < 0.0)
		sign = 1;
	else
		sign = 0;

	int32 intCoefficient, res;
	int32 maxValue = 1 << mantissaSize;
	res = 12 - mantissaSize;

	if ((intCoefficient = (int)(absCoefficient * 4 * maxValue + 0.5))
			< maxValue) {
		splitCoefficient.exponent = 3;
		splitCoefficient.mantissa = intCoefficient << res;
		coefficient = (double)intCoefficient / (double)(4 * maxValue);
	} else if ((intCoefficient = (int)(absCoefficient * 2 * maxValue + 0.5))
			< maxValue) {
		splitCoefficient.exponent = 2;
		splitCoefficient.mantissa = intCoefficient << res;
		coefficient = (double)intCoefficient / (double)(2 * maxValue);
	} else if ((intCoefficient = (int)(absCoefficient * maxValue + 0.5))
			< maxValue) {
		splitCoefficient.exponent = 1;
		splitCoefficient.mantissa = intCoefficient << res;
		coefficient = (double)intCoefficient / (double)maxValue;
	} else if ((intCoefficient = (int)(absCoefficient * maxValue * 0.5 + 0.5))
			< maxValue) {
		splitCoefficient.exponent = 0;
		splitCoefficient.mantissa = intCoefficient << res;
		coefficient = (double)intCoefficient / (double)(maxValue / 2);
	} else {
		// coefficient out of range
		return false;
	}

	splitCoefficient.sign = sign;
	if (sign)
		coefficient = -coefficient;

	return true;
}


static void
update_coefficients(int32 taps, double filterCutOff, bool horizontal, bool isY,
	phase_coefficient* splitCoefficients)
{
	if (filterCutOff < 1)
		filterCutOff = 1;
	if (filterCutOff > 3)
		filterCutOff = 3;

	bool isVerticalUV = !horizontal && !isY;
	int32 mantissaSize = horizontal ? 7 : 6;

	double rawCoefficients[MAX_TAPS * 32], coefficients[NUM_PHASES][MAX_TAPS];

	int32 num = taps * 16;
	for (int32 i = 0; i < num * 2; i++) {
		double sinc;
		double value = (1.0 / filterCutOff) * taps * M_PI * (i - num)
			/ (2 * num);
		if (value == 0.0)
			sinc = 1.0;
		else
			sinc = sin(value) / value;

		// Hamming window
		double window = (0.5 - 0.5 * cos(i * M_PI / num));
		rawCoefficients[i] = sinc * window;
	}

	for (int32 i = 0; i < NUM_PHASES; i++) {
		// Normalise the coefficients
		double sum = 0.0;
		int32 pos;
		for (int32 j = 0; j < taps; j++) {
			pos = i + j * 32;
			sum += rawCoefficients[pos];
		}
		for (int32 j = 0; j < taps; j++) {
			pos = i + j * 32;
			coefficients[i][j] = rawCoefficients[pos] / sum;
		}

		// split them into sign/mantissa/exponent
		for (int32 j = 0; j < taps; j++) {
			pos = j + i * taps;

			split_coefficient(coefficients[i][j], mantissaSize
				+ (((j == (taps - 1) / 2) && !isVerticalUV) ? 2 : 0),
				splitCoefficients[pos]);
		}

		int32 tapAdjust[MAX_TAPS];
		tapAdjust[0] = (taps - 1) / 2;
		for (int32 j = 1, k = 1; j <= tapAdjust[0]; j++, k++) {
			tapAdjust[k] = tapAdjust[0] - j;
			tapAdjust[++k] = tapAdjust[0] + j;
		}

		// Adjust the coefficients
		sum = 0.0;
		for (int32 j = 0; j < taps; j++) {
			sum += coefficients[i][j];
		}

		if (sum != 1.0) {
			for (int32 k = 0; k < taps; k++) {
				int32 tap2Fix = tapAdjust[k];
				double diff = 1.0 - sum;

				coefficients[i][tap2Fix] += diff;
				pos = tap2Fix + i * taps;

				split_coefficient(coefficients[i][tap2Fix], mantissaSize
					+ (((tap2Fix == (taps - 1) / 2) && !isVerticalUV) ? 2 : 0),
					splitCoefficients[pos]);

				sum = 0.0;
				for (int32 j = 0; j < taps; j++) {
					sum += coefficients[i][j];
				}
				if (sum == 1.0)
					break;
			}
		}
	}
}


static void
set_color_key(uint8 red, uint8 green, uint8 blue, uint8 redMask,
	uint8 greenMask, uint8 blueMask)
{
	overlay_registers* registers = gInfo->overlay_registers;

	registers->color_key_red = red;
	registers->color_key_green = green;
	registers->color_key_blue = blue;
	registers->color_key_mask_red = ~redMask;
	registers->color_key_mask_green = ~greenMask;
	registers->color_key_mask_blue = ~blueMask;
	registers->color_key_enabled = true;
}


static void
set_color_key(const overlay_window* window)
{
	switch (gInfo->shared_info->current_mode.space) {
		case B_CMAP8:
			set_color_key(0, 0, window->blue.value, 0x0, 0x0, 0xff);
			break;
		case B_RGB15:
			set_color_key(window->red.value << 3, window->green.value << 3,
				window->blue.value << 3, window->red.mask << 3,
				window->green.mask << 3, window->blue.mask << 3);
			break;
		case B_RGB16:
			set_color_key(window->red.value << 3, window->green.value << 2,
				window->blue.value << 3, window->red.mask << 3,
				window->green.mask << 2, window->blue.mask << 3);
			break;

		default:
			set_color_key(window->red.value, window->green.value,
				window->blue.value, window->red.mask, window->green.mask,
				window->blue.mask);
			break;
	}
}


static void
update_overlay(bool updateCoefficients)
{
	if (!gInfo->shared_info->overlay_active
		|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_965))
		return;

	QueueCommands queue(gInfo->shared_info->primary_ring_buffer);
	queue.PutFlush();
	queue.PutWaitFor(COMMAND_WAIT_FOR_OVERLAY_FLIP);
	queue.PutOverlayFlip(COMMAND_OVERLAY_CONTINUE, updateCoefficients);

	// make sure the flip is done now
	queue.PutWaitFor(COMMAND_WAIT_FOR_OVERLAY_FLIP);
	queue.PutFlush();

	TRACE("%s: UP: %lx, TST: %lx, ST: %lx, CMD: %lx (%lx), ERR: %lx\n",
		__func__, read32(INTEL_OVERLAY_UPDATE),
		read32(INTEL_OVERLAY_TEST), read32(INTEL_OVERLAY_STATUS),
		*(((uint32*)gInfo->overlay_registers) + 0x68/4), read32(0x30168),
		read32(0x2024));
}


static void
show_overlay(void)
{
	if (gInfo->shared_info->overlay_active
		|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_965))
		return;

	gInfo->shared_info->overlay_active = true;
	gInfo->overlay_registers->overlay_enabled = true;

	QueueCommands queue(gInfo->shared_info->primary_ring_buffer);
	queue.PutOverlayFlip(COMMAND_OVERLAY_ON, true);
	queue.PutFlush();

	TRACE("%s: UP: %lx, TST: %lx, ST: %lx, CMD: %lx (%lx), ERR: %lx\n",
		__func__, read32(INTEL_OVERLAY_UPDATE),
		read32(INTEL_OVERLAY_TEST), read32(INTEL_OVERLAY_STATUS),
		*(((uint32*)gInfo->overlay_registers) + 0x68/4),
		read32(0x30168), read32(0x2024));
}


static void
hide_overlay(void)
{
	if (!gInfo->shared_info->overlay_active
		|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_965))
		return;

	overlay_registers* registers = gInfo->overlay_registers;

	gInfo->shared_info->overlay_active = false;
	registers->overlay_enabled = false;

	QueueCommands queue(gInfo->shared_info->primary_ring_buffer);

	// flush pending commands
	queue.PutFlush();
	queue.PutWaitFor(COMMAND_WAIT_FOR_OVERLAY_FLIP);

	// clear overlay enabled bit
	queue.PutOverlayFlip(COMMAND_OVERLAY_CONTINUE, false);
	queue.PutWaitFor(COMMAND_WAIT_FOR_OVERLAY_FLIP);

	// turn off overlay engine
	queue.PutOverlayFlip(COMMAND_OVERLAY_OFF, false);
	queue.PutWaitFor(COMMAND_WAIT_FOR_OVERLAY_FLIP);

	gInfo->current_overlay = NULL;
}


//	#pragma mark -


static const overlay_buffer*
allocate_haswell_sprite_overlay_buffer(color_space colorSpace, uint16 width,
	uint16 height)
{
	haswell_sprite_allocation_layout layout;
	if (haswell_compute_sprite_allocation_layout(colorSpace, width, height,
			layout) != HASWELL_SPRITE_VALID) {
		return NULL;
	}

	overlay* sprite = (overlay*)calloc(1, sizeof(overlay));
	if (sprite == NULL)
		return NULL;

	Autolock locker(gInfo->shared_info->accelerant_lock);
	if (!locker.IsLocked()) {
		free(sprite);
		return NULL;
	}

	status_t status = intel_allocate_memory(layout.allocation_size,
		B_APERTURE_NON_RESERVED, sprite->buffer_base, 4096);
	if (status != B_OK) {
		free(sprite);
		return NULL;
	}

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	sprite->buffer_offset = (uint32)(sprite->buffer_base
		- (addr_t)sharedInfo.graphics_memory);
	sprite->allocation_size = layout.allocation_size;
	sprite->haswell_magic = HASWELL_SPRITE_OVERLAY_MAGIC;

	sprite->buffer.space = colorSpace;
	sprite->buffer.width = width;
	sprite->buffer.height = height;
	sprite->buffer.bytes_per_row = layout.stride;
	sprite->buffer.buffer = (void*)sprite->buffer_base;
	sprite->buffer.buffer_dma = (void*)(sharedInfo.physical_graphics_memory
		+ sprite->buffer_offset);

	// Give clients deterministic initial contents. The buffer remains
	// directly CPU-addressable through the accelerant's mapped GART aperture.
	memset(sprite->buffer.buffer, 0, layout.allocation_size);
	// The aperture mapping may be write-combining. Publish the cleared
	// allocation before it can be bound to a display sprite plane.
	asm volatile("sfence" ::: "memory");
	return &sprite->buffer;
}


static status_t
release_haswell_sprite_overlay_buffer(const overlay_buffer* buffer)
{
	if (buffer == NULL || gInfo == NULL || gInfo->shared_info == NULL)
		return B_BAD_VALUE;

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	// Validate the object under the shared lock, serializing this check with
	// per-pipe binding and release operations in other accelerant clones.
	overlay* sprite = (overlay*)buffer;
	if (&sprite->buffer != buffer
		|| sprite->haswell_magic != HASWELL_SPRITE_OVERLAY_MAGIC
		|| sprite->buffer_base == 0 || sprite->allocation_size == 0) {
		return B_BAD_VALUE;
	}

	// Pipe-qualified reservations hold independent shared references.
	// Never free an allocation while any A/B/C record still names it.
	if (haswell_overlay_buffer_has_pipe_references(
			sharedInfo.haswell_overlay_pipes, sprite->buffer_base)) {
		return B_BUSY;
	}

	// If this is the currently scanned-out legacy allocation, only the
	// verified retirement path may release it. On uncertainty it deliberately
	// keeps the allocation pinned and the caller must retain the object.
	if (sharedInfo.haswell_sprite_buffer_base == sprite->buffer_base) {
		status_t status = intel_haswell_sprite_retire();
		if (status != B_OK)
			return status;
	}

	// Retirement only stops scanout. The overlay object remains the owner
	// until this explicit release call confirms the allocator free.
	status_t status = intel_free_memory_checked(sprite->buffer_base);
	if (status != B_OK)
		return status;
	sprite->buffer_base = 0;

	sprite->haswell_magic = 0;
	free(sprite);
	return B_OK;
}


uint32
intel_overlay_count(const display_mode* mode)
{
	// One conservative native sprite plane is exposed on Haswell.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return 1;

	// TODO: make this depending on the amount of RAM and the screen mode
	// (and we could even have more than one when using 3D as well)
	return 1;
}


const uint32*
intel_overlay_supported_spaces(const display_mode* mode)
{
	static const uint32 kSupportedSpaces[] = {B_RGB15, B_RGB16, B_RGB32,
		B_YCbCr422, 0};
	static const uint32 kSupportedi965Spaces[] = {B_YCbCr422, 0};
	static const uint32 kNoSupportedSpaces[] = {0};
	static const uint32 kHaswellSpriteSpaces[] = {B_RGB32, B_YCbCr422, 0};
	intel_shared_info &sharedInfo = *gInfo->shared_info;

	// Only formats with an explicit Haswell memory-layout mapping are
	// advertised by the native sprite plane.
	if (sharedInfo.device_type.InGroup(INTEL_GROUP_HAS))
		return kHaswellSpriteSpaces;

	if (sharedInfo.device_type.InGroup(INTEL_GROUP_96x))
		return kSupportedi965Spaces;

	return kSupportedSpaces;
}


uint32
intel_overlay_supported_features(uint32 colorSpace)
{
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return 0;

	return B_OVERLAY_COLOR_KEY
		| B_OVERLAY_HORIZONTAL_FILTERING
		| B_OVERLAY_VERTICAL_FILTERING
		| B_OVERLAY_HORIZONTAL_MIRRORING;
}


const overlay_buffer* 
intel_allocate_overlay_buffer(color_space colorSpace, uint16 width,
	uint16 height)
{
	// Haswell sprite allocations use checked native-plane layout rules.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return allocate_haswell_sprite_overlay_buffer(colorSpace, width,
			height);

	TRACE("%s(width %u, height %u, colorSpace %lu)\n", __func__, width,
		height, colorSpace);

	intel_shared_info &sharedInfo = *gInfo->shared_info;
	uint32 bytesPerPixel;

	switch (colorSpace) {
		case B_RGB15:
			bytesPerPixel = 2;
			break;
		case B_RGB16:
			bytesPerPixel = 2;
			break;
		case B_RGB32:
			bytesPerPixel = 4;
			break;
		case B_YCbCr422:
			bytesPerPixel = 2;
			break;
		default:
			return NULL;
	}

	struct overlay* overlay = (struct overlay*)malloc(sizeof(struct overlay));
	if (overlay == NULL)
		return NULL;

	// TODO: locking!

	// alloc graphics mem

	int32 alignment = 0x3f;
	if (sharedInfo.device_type.IsModel(INTEL_MODEL_965))
		alignment = 0xff;

	overlay_buffer* buffer = &overlay->buffer;
	buffer->space = colorSpace;
	buffer->width = width;
	buffer->height = height;
	buffer->bytes_per_row = (width * bytesPerPixel + alignment) & ~alignment;

	status_t status = intel_allocate_memory(buffer->bytes_per_row * height,
		0, overlay->buffer_base);
	if (status < B_OK) {
		free(overlay);
		return NULL;
	}

	if (sharedInfo.device_type.IsModel(INTEL_MODEL_965)) {
		status = intel_allocate_memory(INTEL_i965_OVERLAY_STATE_SIZE,
			B_APERTURE_NON_RESERVED, overlay->state_base);
		if (status < B_OK) {
			intel_free_memory(overlay->buffer_base);
			free(overlay);
			return NULL;
		}

		overlay->state_offset = overlay->state_base
			- (addr_t)gInfo->shared_info->graphics_memory;
	}

	overlay->buffer_offset = overlay->buffer_base
		- (addr_t)gInfo->shared_info->graphics_memory;

	buffer->buffer = (uint8*)overlay->buffer_base;
	buffer->buffer_dma = (uint8*)gInfo->shared_info->physical_graphics_memory
		+ overlay->buffer_offset;

	TRACE("%s: base=%x, offset=%x, address=%x, physical address=%x\n",
		__func__, overlay->buffer_base, overlay->buffer_offset,
		buffer->buffer, buffer->buffer_dma);

	return buffer;
}


status_t
intel_release_overlay_buffer(const overlay_buffer* buffer)
{
	// Release through the native sprite owner, not the legacy overlay engine.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return release_haswell_sprite_overlay_buffer(buffer);

	CALLED();

	struct overlay* overlay = (struct overlay*)buffer;

	// TODO: locking!

	if (gInfo->current_overlay == overlay)
		hide_overlay();

	intel_free_memory(overlay->buffer_base);
	if (gInfo->shared_info->device_type.IsModel(INTEL_MODEL_965))
		intel_free_memory(overlay->state_base);
	free(overlay);

	return B_OK;
}


status_t
intel_get_overlay_constraints(const display_mode* mode,
	const overlay_buffer* buffer, overlay_constraints* constraints)
{
	// The native Haswell sprite path supports only unscaled, unclipped,
	// feature-free 1:1 presentation.
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		if (mode == NULL || buffer == NULL || constraints == NULL)
			return B_BAD_VALUE;
		if (buffer->space != B_RGB32 && buffer->space != B_YCbCr422)
			return B_NOT_SUPPORTED;
		constraints->view.h_alignment = 0;
		constraints->view.v_alignment = 0;
		constraints->view.width_alignment
			= buffer->space == B_YCbCr422 ? 1 : 0;
		constraints->view.height_alignment = 0;
		constraints->view.width.min = 1;
		constraints->view.width.max = buffer->width;
		constraints->view.height.min = 1;
		constraints->view.height.max = buffer->height;
		constraints->window.h_alignment = 0;
		constraints->window.v_alignment = 0;
		constraints->window.width_alignment
			= buffer->space == B_YCbCr422 ? 1 : 0;
		constraints->window.height_alignment = 0;
		constraints->window.width.min = 1;
		constraints->window.width.max = mode->timing.h_display;
		constraints->window.height.min = 1;
		constraints->window.height.max = mode->timing.v_display;
		constraints->h_scale.min = 1.0f;
		constraints->h_scale.max = 1.0f;
		constraints->v_scale.min = 1.0f;
		constraints->v_scale.max = 1.0f;
		return B_OK;
	}

	CALLED();

	// taken from the Radeon driver...

	// scaler input restrictions
	// TODO: check all these values; most of them are probably too restrictive

	// position
	constraints->view.h_alignment = 0;
	constraints->view.v_alignment = 0;

	// alignment
	switch (buffer->space) {
		case B_RGB15:
			constraints->view.width_alignment = 7;
			break;
		case B_RGB16:
			constraints->view.width_alignment = 7;
			break;
		case B_RGB32:
			constraints->view.width_alignment = 3;
			break;
		case B_YCbCr422:
			constraints->view.width_alignment = 7;
			break;
		case B_YUV12:
			constraints->view.width_alignment = 7;
			break;
		default:
			return B_BAD_VALUE;
	}
	constraints->view.height_alignment = 0;

	// size
	constraints->view.width.min = 4;		// make 4-tap filter happy
	constraints->view.height.min = 4;
	constraints->view.width.max = buffer->width;
	constraints->view.height.max = buffer->height;

	// scaler output restrictions
	constraints->window.h_alignment = 0;
	constraints->window.v_alignment = 0;
	constraints->window.width_alignment = 0;
	constraints->window.height_alignment = 0;
	constraints->window.width.min = 2;
	constraints->window.width.max = mode->virtual_width;
	constraints->window.height.min = 2;
	constraints->window.height.max = mode->virtual_height;

	// TODO: the minimum values are not tested
	constraints->h_scale.min = 1.0f / (1 << 4);
	constraints->h_scale.max = buffer->width * 7;
	constraints->v_scale.min = 1.0f / (1 << 4);
	constraints->v_scale.max = buffer->height * 7;

	return B_OK;
}


/*
 * The pipe-qualified implementation now has internal token, buffer-binding,
 * configure, hide, and retirement paths. Keep the advertised ABI version at
 * zero until the hook table integration, full PRM audit, build/test matrix,
 * and physical A/B/C hardware validation are complete. Internal entry points
 * are not a promise of a supported client ABI.
 */
// Pipe-token reservation is deliberately separate from the legacy overlay
// token and never changes the legacy single-overlay contract.
haswell_overlay_token
intel_haswell_allocate_pipe_overlay(haswell_overlay_pipe pipe)
{
	if (gInfo == NULL || gInfo->shared_info == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
		|| pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return 0;

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return 0;

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipe - INTEL_PIPE_A];
	uint64 token = 0;
	if (!haswell_overlay_allocate_pipe_token(record, pipe, token))
		return 0;

	return token;
}


status_t
intel_haswell_release_pipe_overlay(haswell_overlay_token token,
	haswell_overlay_pipe pipe)
{
	if (gInfo == NULL || gInfo->shared_info == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
		|| pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C || token == 0)
		return B_BAD_VALUE;

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipe - INTEL_PIPE_A];
	if (!haswell_overlay_validate_pipe_token(record, pipe, token))
		return B_BAD_VALUE;

	// A reservation can only be released before it owns a surface. Active,
	// retiring, or pinned records require the pipe-specific retirement path.
	if (record.state != HASWELL_OVERLAY_PIPE_ALLOCATED
		|| record.buffer_base != 0 || record.buffer_size != 0
		|| record.pending_surface != 0)
		return B_BUSY;

	if (!haswell_overlay_invalidate_pipe_token(record, pipe, token))
		return B_BAD_VALUE;

	return B_OK;
}


status_t
intel_haswell_bind_pipe_overlay_buffer(haswell_overlay_token token,
	haswell_overlay_pipe pipe, const overlay_buffer* buffer)
{
	if (gInfo == NULL || gInfo->shared_info == NULL || buffer == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
		|| pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C || token == 0) {
		return B_BAD_VALUE;
	}

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	// Keep object validation and reference publication in the same critical
	// section as buffer release.
	overlay* sprite = (overlay*)buffer;
	if (&sprite->buffer != buffer
		|| sprite->haswell_magic != HASWELL_SPRITE_OVERLAY_MAGIC
		|| sprite->buffer_base == 0 || sprite->allocation_size == 0
		|| sprite->buffer.buffer != (void*)sprite->buffer_base) {
		return B_BAD_VALUE;
	}

	addr_t apertureBase = (addr_t)sharedInfo.graphics_memory;
	if (sharedInfo.graphics_memory == NULL
		|| sprite->buffer_base < apertureBase)
		return B_BAD_DATA;

	uint64 offset = sprite->buffer_base - apertureBase;
	if (offset != sprite->buffer_offset
		|| offset > sharedInfo.graphics_memory_size
		|| sprite->allocation_size > sharedInfo.graphics_memory_size - offset
		|| sprite->buffer.buffer_dma
			!= (void*)(sharedInfo.physical_graphics_memory
				+ sprite->buffer_offset)) {
		return B_BAD_DATA;
	}

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipe - INTEL_PIPE_A];
	if (!haswell_overlay_validate_pipe_token(record, pipe, token))
		return B_BAD_VALUE;

	// Pin in the kernel before publishing a shared pipe reference. The
	// allocation registry lock makes this atomic with a concurrent free ioctl.
	status_t status = intel_pin_display_allocation(sprite->buffer_base);
	if (status != B_OK)
		return status;

	if (!haswell_overlay_pipe_bind_buffer(record, pipe, token,
			sprite->buffer_base, sprite->buffer_offset,
			sprite->allocation_size, sprite->buffer.bytes_per_row)) {
		(void)intel_unpin_display_allocation(sprite->buffer_base);
		return B_BUSY;
	}
	return B_OK;
}


status_t
intel_haswell_hide_pipe_overlay(haswell_overlay_token token,
	haswell_overlay_pipe pipe)
{
	if (pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return B_BAD_VALUE;
	return intel_haswell_sprite_retire_pipe(token, (pipe_index)pipe);
}


status_t
intel_haswell_configure_pipe_overlay(haswell_overlay_token token,
	haswell_overlay_pipe pipe, const overlay_buffer* buffer,
	const overlay_window* window, const overlay_view* view)
{
	if (pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C)
		return B_BAD_VALUE;
	return intel_haswell_sprite_configure_pipe(token, (pipe_index)pipe,
		buffer, window, view);
}


status_t
intel_haswell_unbind_pipe_overlay_buffer(haswell_overlay_token token,
	haswell_overlay_pipe pipe)
{
	if (gInfo == NULL || gInfo->shared_info == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
		|| pipe < INTEL_PIPE_A || pipe > INTEL_PIPE_C || token == 0) {
		return B_BAD_VALUE;
	}

	intel_shared_info& sharedInfo = *gInfo->shared_info;
	Autolock locker(sharedInfo.accelerant_lock);
	if (!locker.IsLocked())
		return B_ERROR;

	haswell_overlay_pipe_record& record
		= sharedInfo.haswell_overlay_pipes[pipe - INTEL_PIPE_A];
	if (!haswell_overlay_validate_pipe_token(record, pipe, token))
		return B_BAD_VALUE;

	// This succeeds only before configure has armed hardware scanout.
	// Preserve the software binding if the kernel refuses to drop its pin.
	haswell_overlay_pipe_record previousRecord = record;
	if (!haswell_overlay_pipe_unbind_buffer(record, pipe, token))
		return B_BUSY;
	status_t status = intel_unpin_display_allocation(previousRecord.buffer_base);
	if (status != B_OK) {
		record = previousRecord;
		return status;
	}
	return B_OK;
}


uint32
intel_haswell_overlay_extension_version(void)
{
	if (gInfo == NULL || gInfo->shared_info == NULL
		|| !gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
		return B_HASWELL_OVERLAY_EXTENSION_VERSION_NONE;

	return B_HASWELL_OVERLAY_EXTENSION_VERSION_NONE;
}


overlay_token
intel_allocate_overlay(void)
{
	CALLED();

	// we only have a single overlay channel
	if (atomic_or(&gInfo->shared_info->overlay_channel_used, 1) != 0)
		return NULL;

	return (overlay_token)++gInfo->shared_info->overlay_token;
}


status_t
intel_release_overlay(overlay_token overlayToken)
{
	CALLED();

	// we only have a single token, which simplifies this
	if (overlayToken != (overlay_token)gInfo->shared_info->overlay_token)
		return B_BAD_VALUE;

	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		status_t status = intel_haswell_sprite_hide();
		if (status != B_OK)
			return status;
	}

	atomic_and(&gInfo->shared_info->overlay_channel_used, 0);
	return B_OK;
}


status_t
intel_configure_overlay(overlay_token overlayToken,
	const overlay_buffer* buffer, const overlay_window* window,
	const overlay_view* view)
{
	if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
		if (overlayToken != (overlay_token)gInfo->shared_info->overlay_token)
			return B_BAD_VALUE;
		return intel_haswell_sprite_configure(buffer, window, view);
	}

	CALLED();

	if (overlayToken != (overlay_token)gInfo->shared_info->overlay_token)
		return B_BAD_VALUE;

	if (window == NULL || view == NULL) {
		hide_overlay();
		return B_OK;
	}

	struct overlay* overlay = (struct overlay*)buffer;
	overlay_registers* registers = gInfo->overlay_registers;
	intel_shared_info &sharedInfo = *gInfo->shared_info;
	bool updateCoefficients = false;
	uint32 bytesPerPixel = 2;

	switch (buffer->space) {
		case B_RGB15:
			registers->source_format = OVERLAY_FORMAT_RGB15;
			break;
		case B_RGB16:
			registers->source_format = OVERLAY_FORMAT_RGB16;
			break;
		case B_RGB32:
			registers->source_format = OVERLAY_FORMAT_RGB32;
			bytesPerPixel = 4;
			break;
		case B_YCbCr422:
			registers->source_format = OVERLAY_FORMAT_YCbCr422;
			break;
	}

	if (!gInfo->shared_info->overlay_active
		|| memcmp(&gInfo->last_overlay_view, view, sizeof(overlay_view)) != 0
		|| memcmp(&gInfo->last_overlay_frame, window, sizeof(overlay_frame)) != 0) {
		// scaling has changed, program window and scaling factor

		// clip the window to on screen bounds
		// TODO: this is not yet complete or correct - especially if we start
		// to support moving the display!
		int32 left, top, right, bottom;
		left = window->h_start;
		right = window->h_start + window->width;
		top = window->v_start;
		bottom = window->v_start + window->height;
		if (left < 0)
			left = 0;
		if (top < 0)
			top = 0;
		if (right > sharedInfo.current_mode.timing.h_display)
			right = sharedInfo.current_mode.timing.h_display;
		if (bottom > sharedInfo.current_mode.timing.v_display)
			bottom = sharedInfo.current_mode.timing.v_display;
		if (left >= right || top >= bottom) {
			// overlay is not within visible bounds
			hide_overlay();
			return B_OK;
		}

		registers->window_left = left;
		registers->window_top = top;
		registers->window_width = right - left;
		registers->window_height = bottom - top;

		uint32 horizontalScale = (view->width << 12) / window->width;
		uint32 verticalScale = (view->height << 12) / window->height;
		uint32 horizontalScaleUV = horizontalScale >> 1;
		uint32 verticalScaleUV = verticalScale >> 1;
		horizontalScale = horizontalScaleUV << 1;
		verticalScale = verticalScaleUV << 1;

		// we need to offset the overlay view to adapt it to the clipping
		// (in addition to whatever offset is desired already)
		left = view->h_start - (int32)((window->h_start - left)
			* (horizontalScale / 4096.0) + 0.5);
		top = view->v_start - (int32)((window->v_start - top)
			* (verticalScale / 4096.0) + 0.5);
		right = view->h_start + view->width;
		bottom = view->v_start + view->height;

		gInfo->overlay_position_buffer_offset = buffer->bytes_per_row * top
			+ left * bytesPerPixel;

		// Note: in non-planar mode, you *must* not program the source
		// width/height UV registers - they must stay cleared, or the chip is
		// doing strange stuff.
		// On the other hand, you have to program the UV scaling registers, or
		// the result will be wrong, too.
		registers->source_width_rgb = right - left;
		registers->source_height_rgb = bottom - top;
		if (gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_8xx)) {
			registers->source_bytes_per_row_rgb = (((overlay->buffer_offset
				+ (view->width << 1) + 0x1f) >> 5)
				- (overlay->buffer_offset >> 5) - 1) << 2;
		} else {
			int yaddress = overlay->buffer_offset;
			int yswidth = view->width << 1;
			registers->source_bytes_per_row_rgb = (((((yaddress
				+ yswidth + 0x3f) >> 6) - (yaddress >> 6)) << 1) - 1) << 2;
		}

		// horizontal scaling
		registers->scale_rgb.horizontal_downscale_factor
			= horizontalScale >> 12;
		registers->scale_rgb.horizontal_scale_fraction
			= horizontalScale & 0xfff;
		registers->scale_uv.horizontal_downscale_factor
			= horizontalScaleUV >> 12;
		registers->scale_uv.horizontal_scale_fraction
			= horizontalScaleUV & 0xfff;

		// vertical scaling
		registers->scale_rgb.vertical_scale_fraction = verticalScale & 0xfff;
		registers->scale_uv.vertical_scale_fraction = verticalScaleUV & 0xfff;
		registers->vertical_scale_rgb = verticalScale >> 12;
		registers->vertical_scale_uv = verticalScaleUV >> 12;

		TRACE("scale: h = %ld.%ld, v = %ld.%ld\n", horizontalScale >> 12,
			horizontalScale & 0xfff, verticalScale >> 12,
			verticalScale & 0xfff);

		if (verticalScale != gInfo->last_vertical_overlay_scale
			|| horizontalScale != gInfo->last_horizontal_overlay_scale) {
			// Recompute phase coefficients (taken from X driver)
			updateCoefficients = true;

			phase_coefficient coefficients[NUM_HORIZONTAL_TAPS * NUM_PHASES];
			update_coefficients(NUM_HORIZONTAL_TAPS, horizontalScale / 4096.0,
				true, true, coefficients);

			phase_coefficient coefficientsUV[
				NUM_HORIZONTAL_UV_TAPS * NUM_PHASES];
			update_coefficients(NUM_HORIZONTAL_UV_TAPS,
				horizontalScaleUV / 4096.0, true, false, coefficientsUV);

			int32 pos = 0;
			for (int32 i = 0; i < NUM_PHASES; i++) {
				for (int32 j = 0; j < NUM_HORIZONTAL_TAPS; j++) {
					registers->horizontal_coefficients_rgb[pos]
						= coefficients[pos].sign << 15
							| coefficients[pos].exponent << 12
							| coefficients[pos].mantissa;
					pos++;
				}
			}

			pos = 0;
			for (int32 i = 0; i < NUM_PHASES; i++) {
				for (int32 j = 0; j < NUM_HORIZONTAL_UV_TAPS; j++) {
					registers->horizontal_coefficients_uv[pos]
						= coefficientsUV[pos].sign << 15
							| coefficientsUV[pos].exponent << 12
							| coefficientsUV[pos].mantissa;
					pos++;
				}
			}

			gInfo->last_vertical_overlay_scale = verticalScale;
			gInfo->last_horizontal_overlay_scale = horizontalScale;
		}

		gInfo->last_overlay_view = *view;
		gInfo->last_overlay_frame = *(overlay_frame*)window;
	}

	registers->color_control_output_mode = true;
	registers->select_pipe = 0;

	// program buffer

	registers->buffer_rgb0
		= overlay->buffer_offset + gInfo->overlay_position_buffer_offset;
	registers->stride_rgb = buffer->bytes_per_row;

	registers->mirroring_mode
		= (window->flags & B_OVERLAY_HORIZONTAL_MIRRORING) != 0
			? OVERLAY_MIRROR_HORIZONTAL : OVERLAY_MIRROR_NORMAL;
	registers->ycbcr422_order = 0;

	if (!gInfo->shared_info->overlay_active) {
		// overlay is shown for the first time
		set_color_key(window);
		show_overlay();
	} else
		update_overlay(updateCoefficients);

	gInfo->current_overlay = overlay;
	return B_OK;
}

