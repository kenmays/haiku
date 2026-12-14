/*
 * Copyright 2006-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "accelerant_protos.h"
#include "accelerant.h"


// Backlight hooks are meaningful only for an internal panel. Legacy
// platforms identify LVDS during port probing. DDI platforms use the VBT child
// device table to identify an internal DisplayPort/eDP connector. Do not infer
// a panel from the mobile SKU bit or panel timings alone: either can be present
// without a PWM-controlled internal panel.
static bool
has_backlight_control()
{
	if (gInfo == NULL || gInfo->shared_info == NULL)
		return false;

	const intel_shared_info& shared = *gInfo->shared_info;

	// Both the legacy LVDS and DDI PWM paths need a complete VBT PWM entry.
	// In particular, do not expose brightness hooks just because LVDS was
	// detected: a missing/truncated VBT block or zero frequency leaves the
	// PWM period and minimum-brightness configuration untrustworthy.
	if (!shared.got_vbt || !shared.backlight_config_valid
		|| shared.backlight_pwm_frequency == 0
		|| shared.backlight_control_method
			!= INTEL_BACKLIGHT_CONTROL_DISPLAY_DDI)
		return false;

	// Controller 1 is the BXT secondary PWM block and is supported here only
	// on Apollo Lake. All other platforms must use the primary controller.
	if (shared.backlight_controller > 1
		|| (shared.backlight_controller == 1
			&& shared.pch_info != INTEL_PCH_APL))
		return false;

	// Legacy platforms identify their internal panel through LVDS port
	// probing. DDI platforms instead identify eDP through the VBT child-device
	// table. Do not infer a panel from the mobile SKU bit or panel timings.
	if ((gInfo->head_mode & HEAD_MODE_LVDS_PANEL) != 0)
		return shared.backlight_controller == 0;

	if (!shared.device_type.HasDDI())
		return false;

	uint32 configCount = shared.device_config_count;
	if (configCount > B_COUNT_OF(shared.device_configs))
		configCount = B_COUNT_OF(shared.device_configs);
	for (uint32 i = 0; i < configCount; i++) {
		const child_device_config& config = shared.device_configs[i];
		const uint16 internalDisplayPort = DEVICE_TYPE_INTERNAL_CONNECTOR
			| DEVICE_TYPE_DISPLAYPORT_OUTPUT;
		if ((config.device_type & internalDisplayPort) == internalDisplayPort
			&& config.dvo_port <= DVO_PORT_HDMII)
			return true;
	}

	return false;
}


extern "C" void*
get_accelerant_hook(uint32 feature, void* data)
{
	switch (feature) {
		/* general */
		case B_INIT_ACCELERANT:
			return (void*)intel_init_accelerant;
		case B_UNINIT_ACCELERANT:
			return (void*)intel_uninit_accelerant;
		case B_CLONE_ACCELERANT:
			return (void*)intel_clone_accelerant;
		case B_ACCELERANT_CLONE_INFO_SIZE:
			return (void*)intel_accelerant_clone_info_size;
		case B_GET_ACCELERANT_CLONE_INFO:
			return (void*)intel_get_accelerant_clone_info;
		case B_GET_ACCELERANT_DEVICE_INFO:
			return (void*)intel_get_accelerant_device_info;
		case B_ACCELERANT_RETRACE_SEMAPHORE:
			return (void*)intel_accelerant_retrace_semaphore;

		/* mode configuration */
		case B_ACCELERANT_MODE_COUNT:
			return (void*)intel_accelerant_mode_count;
		case B_GET_MODE_LIST:
			return (void*)intel_get_mode_list;
		case B_PROPOSE_DISPLAY_MODE:
			return (void*)intel_propose_display_mode;
		case B_GET_PREFERRED_DISPLAY_MODE:
			return (void*)intel_get_preferred_mode;
		case B_SET_DISPLAY_MODE:
			return (void*)intel_set_display_mode;
		case B_GET_DISPLAY_MODE:
			return (void*)intel_get_display_mode;
#ifdef __HAIKU__
		case B_GET_EDID_INFO:
			return (void*)intel_get_edid_info;

		/* laptop panel backlight */
		case B_SET_BRIGHTNESS:
			if (has_backlight_control())
				return (void*)intel_set_brightness;
		case B_GET_BRIGHTNESS:
			if (has_backlight_control())
				return (void*)intel_get_brightness;

			return NULL;
#endif
		case B_GET_FRAME_BUFFER_CONFIG:
			return (void*)intel_get_frame_buffer_config;
		case B_GET_PIXEL_CLOCK_LIMITS:
			return (void*)intel_get_pixel_clock_limits;
		case B_MOVE_DISPLAY:
			return (void*)intel_move_display;
		case B_SET_INDEXED_COLORS:
			return (void*)intel_set_indexed_colors;
		case B_GET_TIMING_CONSTRAINTS:
			return (void*)intel_get_timing_constraints;

		/* DPMS */
		case B_DPMS_CAPABILITIES:
			return (void*)intel_dpms_capabilities;
		case B_DPMS_MODE:
			return (void*)intel_dpms_mode;
		case B_SET_DPMS_MODE:
			return (void*)intel_set_dpms_mode;

		/* cursor management */
		case B_SET_CURSOR_BITMAP:
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
				&& gInfo->shared_info->cursor_memory != NULL)
				return (void*)intel_set_cursor_bitmap;
			return NULL;

		case B_SET_CURSOR_SHAPE:
			if (gInfo->shared_info->cursor_memory != NULL)
				return (void*)intel_set_cursor_shape;
		case B_MOVE_CURSOR:
			if (gInfo->shared_info->cursor_memory != NULL)
				return (void*)intel_move_cursor;
		case B_SHOW_CURSOR:
			if (gInfo->shared_info->cursor_memory != NULL)
				return (void*)intel_show_cursor;

			return NULL;

		/* engine/synchronization */
		case B_ACCELERANT_ENGINE_COUNT:
			return (void*)intel_accelerant_engine_count;
		case B_ACQUIRE_ENGINE:
			return (void*)intel_acquire_engine;
		case B_RELEASE_ENGINE:
			return (void*)intel_release_engine;
		case B_WAIT_ENGINE_IDLE:
			return (void*)intel_wait_engine_idle;
		case B_GET_SYNC_TOKEN:
			return (void*)intel_get_sync_token;
		case B_SYNC_TO_TOKEN:
			return (void*)intel_sync_to_token;

		/* 2D acceleration */
		case B_SCREEN_TO_SCREEN_BLIT:
			return (void*)intel_screen_to_screen_blit;
		case B_FILL_RECTANGLE:
			return (void*)intel_fill_rectangle;
		case B_INVERT_RECTANGLE:
			return (void*)intel_invert_rectangle;
		case B_FILL_SPAN:
			return (void*)intel_fill_span;

		// Optional pipe-qualified Haswell overlay extension. Only the
		// version query is exposed while the extension reports version zero;
		// allocation/configure/release hooks remain unavailable.
		case B_HASWELL_OVERLAY_EXTENSION_VERSION:
			if (gInfo != NULL && gInfo->shared_info != NULL
				&& gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS))
				return (void*)intel_haswell_overlay_extension_version;
			return NULL;

		case B_HASWELL_ALLOCATE_PIPE_OVERLAY:
		case B_HASWELL_RELEASE_PIPE_OVERLAY:
		case B_HASWELL_CONFIGURE_PIPE_OVERLAY:
		case B_HASWELL_HIDE_PIPE_OVERLAY:
			return NULL;

		// overlay
		case B_OVERLAY_COUNT:
			return (void*)intel_overlay_count;
		case B_OVERLAY_SUPPORTED_SPACES:
			return (void*)intel_overlay_supported_spaces;
		case B_OVERLAY_SUPPORTED_FEATURES:
			return (void*)intel_overlay_supported_features;
		case B_ALLOCATE_OVERLAY_BUFFER:
			// Haswell uses the native Gen7.5 sprite-plane implementation.
			// Keep the older unsupported-generation exclusions, but do not
			// classify Haswell as a legacy-overlay-only unsupported device.
			if (!gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)
				&& (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_91x)
					|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_94x)
					|| gInfo->shared_info->device_type.IsModel(INTEL_MODEL_965M)
					|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_G4x)
					|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_PIN)
					|| gInfo->shared_info->device_type.InGroup(INTEL_GROUP_ILK)
					|| gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_SER5)
					|| gInfo->shared_info->device_type.InFamily(INTEL_FAMILY_SOC0)))
				return NULL;

			return (void*)intel_allocate_overlay_buffer;
		case B_RELEASE_OVERLAY_BUFFER:
		case B_GET_OVERLAY_CONSTRAINTS:
		case B_ALLOCATE_OVERLAY:
		case B_RELEASE_OVERLAY:
		case B_CONFIGURE_OVERLAY:
			// Haswell callbacks dispatch to the native sprite-plane path in
			// overlay.cpp; other generations retain the legacy implementation.
			if (gInfo->shared_info->device_type.InGroup(INTEL_GROUP_HAS)) {
				switch (feature) {
					case B_RELEASE_OVERLAY_BUFFER:
						return (void*)intel_release_overlay_buffer;
					case B_GET_OVERLAY_CONSTRAINTS:
						return (void*)intel_get_overlay_constraints;
					case B_ALLOCATE_OVERLAY:
						return (void*)intel_allocate_overlay;
					case B_RELEASE_OVERLAY:
						return (void*)intel_release_overlay;
					case B_CONFIGURE_OVERLAY:
						return (void*)intel_configure_overlay;
				}
				return NULL;
			}

			switch (feature) {
				case B_RELEASE_OVERLAY_BUFFER:
					return (void*)intel_release_overlay_buffer;
				case B_GET_OVERLAY_CONSTRAINTS:
					return (void*)intel_get_overlay_constraints;
				case B_ALLOCATE_OVERLAY:
					return (void*)intel_allocate_overlay;
				case B_RELEASE_OVERLAY:
					return (void*)intel_release_overlay;
				case B_CONFIGURE_OVERLAY:
					return (void*)intel_configure_overlay;
			}
			return NULL;
	}

	return NULL;
}

