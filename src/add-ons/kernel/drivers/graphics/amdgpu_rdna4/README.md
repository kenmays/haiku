# AMDGPU RDNA4 kernel driver

This is the planned kernel-side home for the Navi 44/Navi 48 driver. The
kernel driver owns PCI discovery, BAR mapping, device reset, firmware loading,
interrupts, memory management, GPU scheduling, and the shared device ABI.

The userspace accelerant must not program privileged MMIO registers directly.
It communicates with this driver through a versioned, size-checked ioctl/device
interface and shared-memory objects with explicit lifetime and synchronization
rules.

## Initial supported ASIC targets

- Navi 44: PCI ID 1002:7590, GC 12.0.0 / gfx1200 family mapping to be verified
  against the exact ASIC/IP discovery path.
- Navi 48: PCI ID 1002:7550, GC 12.0.1 / gfx1201 family.
- Navi 48 Pro: PCI ID 1002:7551, subject to board and firmware validation.

PCI IDs identify the ASIC family only. They do not encode VRAM size, connector
routing, PHY wiring, board power limits, or the exact supported display modes.

## Kernel/accelerant ABI

The portable ABI header is currently at
`src/add-ons/accelerants/amdgpu_rdna4/kernel/device_abi.h`. ABI version 1.1
reuses reserved space in `Rdna4SharedInfo` for a framebuffer descriptor:
shared-area ID, dimensions, stride, Haiku color-space value, flags, and byte
size. It contains no userspace pointers. The kernel owns creation, mapping,
lifetime, and synchronization of the shared framebuffer area; the accelerant
clones the area and uses the CPU renderer only when the descriptor advertises
CPU mapping.

## Required kernel-side stages

1. PCI and IP-block discovery; validate BAR resources and device identity.
2. Reset/quiesce and establish safe MMIO access.
3. Version-aware PSP firmware/container validation and PSP command submission.
4. SMU/GFX/SDMA firmware bring-up using IP-version-specific firmware requests.
5. VRAM/GTT discovery and safe GPU/CPU mapping.
6. Interrupt and fence infrastructure.
7. DCN401/DMUB initialization and connector/HPD services.
8. Versioned device ABI for the accelerant.

## Resource lifetime and unload contract

The Haiku PCI lease and top-level device expose `HasPendingCleanup()` so an
owner can detect retained PCI reservations, BAR mappings, saved PCI command
state, AUX objects, and discovery/TMR resources. A failed `Shutdown()` is not
permission to destroy the owner: keep the device and its PCI/TMR callback
providers alive and retry shutdown. The destructor is only a best-effort last
attempt and cannot preserve a kernel reservation cookie after object lifetime
ends. The current kernel driver remains probe-only and does not instantiate
these lease objects; its `uninit_driver()` therefore has no live lease to tear
down. Any future live-device integration must add a persistent per-device
owner and a tested module-unload policy before acquiring hardware.

## Safety

No register offsets, PSP command packet layouts, firmware offsets, or DCN401
register sequences are guessed here. Those must be ported from the matching
upstream AMDGPU IP-version implementation and reviewed against public hardware
documentation. Firmware blobs are not stored in this source tree.

This directory is documentation-only at this stage. The first kernel code
should be added only after the ABI and device ownership model are reviewed.
