/*
 * Copyright 2026, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Fixed-width, versioned kernel/accelerant ABI data structures.
 *
 * This header intentionally contains no MMIO addresses, userspace pointers,
 * or architecture-sized types. The ioctl dispatch and shared-area lifetime
 * contract are implemented by the kernel driver, not this portable header.
 */
#ifndef HAIKU_AMDGPU_RDNA4_DEVICE_ABI_H
#define HAIKU_AMDGPU_RDNA4_DEVICE_ABI_H

#include <stddef.h>
#include <stdint.h>

#define RDNA4_ABI_MAGIC 0x344E4452U /* "RDN4" in little-endian bytes */
#define RDNA4_ABI_MAJOR 1
#define RDNA4_ABI_MINOR 4

#define RDNA4_MAX_DISPLAY_HEADS 6

// Probe-only kernel ioctl. It returns Rdna4DeviceInfo and never exposes BAR
// addresses or mapped kernel pointers.
#define RDNA4_IOCTL_GET_DEVICE_INFO 0x52440001U
// Upload a flat, validated PSP SOS/TA pair into kernel-owned staging memory.
// This does not start PSP firmware or grant DMA access.
#define RDNA4_IOCTL_SET_PSP_FIRMWARE 0x52440002U
// Release the currently staged PSP firmware pair for this device.
#define RDNA4_IOCTL_CLEAR_PSP_FIRMWARE 0x52440003U
// Explicitly reserve the PCI function and map BAR5; bus mastering stays off.
#define RDNA4_IOCTL_ACQUIRE_PCI 0x52440004U
// Tear down all device resources while retaining the persistent owner object.
#define RDNA4_IOCTL_RELEASE_PCI 0x52440005U
// Return PCI/MMIO ownership flags without exposing kernel pointers.
#define RDNA4_IOCTL_GET_HARDWARE_STATE 0x52440006U
// Read a fixed-width, read-only snapshot of IFWI readiness and VRAM scratch data.
#define RDNA4_IOCTL_READ_TMR_SNAPSHOT 0x52440007U
// Acquire and validate the firmware IP Discovery table after PCI acquisition.
#define RDNA4_IOCTL_ACQUIRE_DISCOVERY 0x52440008U
// Load the kernel-selected standard PSP SOS/TA pair for a discovered MP0.
#define RDNA4_IOCTL_LOAD_PSP_FIRMWARE 0x52440009U

enum Rdna4AbiFlag : uint32_t {
	RDNA4_ABI_FLAG_REGISTER_BAR_VALID = 1U << 0,
	RDNA4_ABI_FLAG_PROBE_ONLY = 1U << 1
};

enum Rdna4AsicFamily : uint32_t {
	RDNA4_ASIC_UNKNOWN = 0,
	RDNA4_ASIC_NAVI44 = 1,
	RDNA4_ASIC_NAVI48 = 2
};

enum Rdna4DeviceCapability : uint64_t {
	RDNA4_CAP_DISPLAY = 1ULL << 0,
	RDNA4_CAP_DP_UHBR = 1ULL << 1,
	RDNA4_CAP_HDMI_FRL = 1ULL << 2,
	RDNA4_CAP_CPU_2D_FALLBACK = 1ULL << 3,
	RDNA4_CAP_GPU_2D = 1ULL << 4
};

enum Rdna4SharedFlag : uint32_t {
	RDNA4_SHARED_DEVICE_READY = 1U << 0,
	RDNA4_SHARED_DISPLAY_READY = 1U << 1,
	RDNA4_SHARED_HARDWARE_ACCELERATION = 1U << 2,
	RDNA4_SHARED_FRAMEBUFFER_MAPPED = 1U << 3
};

struct Rdna4AbiHeader {
	uint32_t magic;
	uint32_t struct_size;
	uint16_t major_version;
	uint16_t minor_version;
	uint32_t flags;
};

struct Rdna4DeviceInfo {
	Rdna4AbiHeader header;
	uint16_t pci_vendor_id;
	uint16_t pci_device_id;
	uint16_t pci_subsystem_vendor_id;
	uint16_t pci_subsystem_device_id;
	uint32_t asic_family;
	uint32_t gfx_ip_version;
	uint32_t display_ip_version;
	uint64_t capabilities;
	uint64_t vram_size_bytes;
	uint32_t display_head_count;
	uint32_t reserved[7];
};

enum Rdna4HardwareStateFlag : uint32_t {
	RDNA4_HW_STATE_PCI_RESERVED = 1U << 0,
	RDNA4_HW_STATE_MMIO_MAPPED = 1U << 1,
	RDNA4_HW_STATE_CLEANUP_REQUIRED = 1U << 2,
	RDNA4_HW_STATE_DISCOVERY_READY = 1U << 3,
	RDNA4_HW_STATE_PSP_FIRMWARE_LOADED = 1U << 4
};

struct Rdna4HardwareState {
	Rdna4AbiHeader header;
	uint32_t flags;
	uint32_t reserved[3];
};

enum Rdna4TmrSnapshotFlag : uint32_t {
	RDNA4_TMR_SNAPSHOT_IFWI_READY = 1U << 0
};

struct Rdna4TmrSnapshot {
	Rdna4AbiHeader header;
	uint32_t flags;
	uint32_t scratch_size;
	uint32_t scratch_offset_low;
	uint32_t scratch_offset_high;
	uint64_t vram_size_bytes;
	uint32_t reserved[4];
};

struct Rdna4PspFirmwareRequest {
	Rdna4AbiHeader header;
	uint32_t die_id;
	uint32_t mp0_instance;
	uint32_t reserved[2];
};

struct Rdna4DisplayHeadInfo {
	uint32_t head_id;
	uint32_t flags;
	uint32_t max_pixel_clock_khz;
	uint32_t max_width;
	uint32_t max_height;
	uint32_t reserved[3];
};

enum Rdna4FramebufferFlag : uint32_t {
	RDNA4_FB_SCANOUT = 1U << 0,
	RDNA4_FB_CPU_MAPPABLE = 1U << 1,
	RDNA4_FB_GPU_MAPPABLE = 1U << 2
};

struct Rdna4FramebufferInfo {
	int32_t area_id;
	uint32_t width;
	uint32_t height;
	uint32_t bytes_per_row;
	uint32_t color_space;
	uint32_t flags;
	uint64_t size_bytes;
};

struct Rdna4SharedInfo {
	Rdna4AbiHeader header;
	uint64_t generation;
	uint64_t capabilities;
	uint32_t active_head_mask;
	uint32_t head_count;
	Rdna4DisplayHeadInfo heads[RDNA4_MAX_DISPLAY_HEADS];
	Rdna4FramebufferInfo framebuffer;
	uint32_t reserved[8];
};

enum class Rdna4AbiStatus : uint8_t {
	Ok,
	InvalidArgument,
	BadMagic,
	UnsupportedMajor,
	Truncated,
	UnsupportedSize
};

/*
 * A request may be larger than this build's known structure to permit
 * compatible minor-version extension. The caller must still provide the
 * complete declared size. The kernel copies only fields it understands.
 */
static inline Rdna4AbiStatus
ValidateRdna4AbiHeader(const Rdna4AbiHeader* header, size_t bufferSize,
	size_t minimumSize, size_t knownSize)
{
	if (header == nullptr || minimumSize < sizeof(Rdna4AbiHeader)
		|| knownSize < minimumSize) {
		return Rdna4AbiStatus::InvalidArgument;
	}
	if (bufferSize < sizeof(Rdna4AbiHeader))
		return Rdna4AbiStatus::Truncated;
	if (header->magic != RDNA4_ABI_MAGIC)
		return Rdna4AbiStatus::BadMagic;
	if (header->major_version != RDNA4_ABI_MAJOR)
		return Rdna4AbiStatus::UnsupportedMajor;
	if (header->struct_size < minimumSize
		|| header->struct_size > bufferSize) {
		return Rdna4AbiStatus::Truncated;
	}
	// A newer minor structure may append fields. Reject undersized known
	// requests, but do not require the caller to match this build's size.
	if (header->struct_size < knownSize
		&& header->minor_version >= RDNA4_ABI_MINOR) {
		return Rdna4AbiStatus::UnsupportedSize;
	}
	return Rdna4AbiStatus::Ok;
}

#endif
