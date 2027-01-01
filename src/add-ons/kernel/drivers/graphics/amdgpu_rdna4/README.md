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

## PSP firmware handoff status

The probe node now accepts two additional ioctls:

- `RDNA4_IOCTL_SET_PSP_FIRMWARE`: copies one bounded, flat SOS/TA request from
  userland into kernel-owned memory, validates both PSP containers, then
  atomically replaces the staged pair under a semaphore.
- `RDNA4_IOCTL_CLEAR_PSP_FIRMWARE`: releases the staged pair.

The request is capped at a 32-byte header plus two 16 MiB blobs. The kernel
never retains user pointers. Failed copies or validation leave the previous
staged pair intact. The probe node is exclusive-open, preventing two userland
clients from replacing or clearing each other's staged pair. Closing the node
releases the open lease; the staged pair remains until explicitly cleared or
the driver unloads. This is only
firmware staging: there is no ioctl to execute firmware, no PSP boot, and no
DMA or bus-mastering permission is granted. `HaikuRdna4Device::AdoptStagedPspFirmware()` now provides the ownership
boundary for a future persistent-device handoff: it validates the SOS/TA pair
again, checks that the discovered MP0 IP revision is supported by the exact
PSP 14.0 firmware selector, copies both blobs into device-owned allocations,
and installs a matching release callback so `Shutdown()` frees only those
owned copies. The handoff ABI now carries an explicit, validated kicker
variant bit; the device-side selector rejects kicker firmware on unsupported
PSP revisions instead of silently treating it as standard firmware. The caller
must keep the staging lock held while the borrowed handoff view is in use.
This method does not activate hardware. The probe
node's ioctl path is not yet connected to a live `HaikuRdna4Device`; persistent
per-device discovery and lifecycle wiring remain outstanding.

The probe ioctl/close entry points now validate that the supplied cookie
matches one of the driver's published per-device records before dereferencing
it. `DeviceOpen()` also clears the output cookie before attempting a
lookup, so failed opens cannot leave a stale caller value. This is defensive
cookie validation only; it does not replace the future persistent hardware
owner or solve device-removal synchronization.

## Required kernel-side stages

1. PCI and IP-block discovery; validate BAR resources and device identity.
2. Reset/quiesce and establish safe MMIO access.
3. Connect staged firmware to the persistent device owner and implement a
   separately gated, failure-safe PSP boot transaction.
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

The kernel node remains probe-only with respect to hardware activation. It now
contains a limited firmware-staging ioctl, but it still does not reserve the
GPU, map BARs for runtime, enable bus mastering, reset hardware, boot PSP, or
advertise an accelerant.
