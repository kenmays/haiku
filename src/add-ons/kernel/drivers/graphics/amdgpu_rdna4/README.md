# AMDGPU RDNA4 Haiku kernel add-on

This add-on is the kernel-side PCI probe and explicit ownership boundary for the
Navi44/Navi48 development work. It is **not yet a complete AMDGPU kernel
driver** and does not publish a functional display accelerant.

## PCI IDs and qualification policy

The authoritative table is
`src/add-ons/accelerants/amdgpu_rdna4/kernel/pci_ids.cpp`:

| PCI ID | ASIC | Qualification |
|---|---|---|
| `1002:7550` | Navi48 / GC 12.0.1 / gfx1201 | Display candidate; initial DCN401 development target |
| `1002:7551` | Navi48 AI PRO | Probe-only pending board/firmware/display validation |
| `1002:7590` | Navi44 / GC 12.0.0 / gfx1200 | Probe-only pending exact display-IP and board validation |

The driver checks the PCI display/VGA class and endpoint header before
publishing a function. ASIC-family detection is not display qualification.
Only IDs carrying `RDNA4_PCI_DISPLAY_CANDIDATE` and not carrying
`RDNA4_PCI_PROBE_ONLY` pass the centralized `IsRdna4DisplayQualified()`
gate. Both PCI lease acquisition and TMR snapshot access use this gate.
Unknown IDs remain unbound.

PCI IDs do not encode VRAM capacity, connector routing, PHY wiring, board power
limits, subsystem-specific quirks or supported display modes.

## Implemented kernel interface

The shared fixed-width ABI is
`src/add-ons/accelerants/amdgpu_rdna4/kernel/device_abi.h` (ABI 1.3).
Implemented ioctls include:

- `RDNA4_IOCTL_GET_DEVICE_INFO`: returns PCI identity, ASIC/IP family and
  probe flags; does not expose physical BAR addresses or kernel pointers.
- `RDNA4_IOCTL_SET_PSP_FIRMWARE` / `CLEAR_PSP_FIRMWARE`: bounded, validated
  SOS/TA firmware staging in kernel-owned memory. Staging does not execute
  firmware or grant DMA/bus-mastering permission.
- `RDNA4_IOCTL_ACQUIRE_PCI` / `RELEASE_PCI`: explicit root-only PCI lease and
  BAR5 mapping for the display-qualified 7550 target; release runs owner
  teardown and retains the owner object.
- `RDNA4_IOCTL_GET_HARDWARE_STATE`: reports PCI reservation, MMIO mapping and
  pending-cleanup flags.
- `RDNA4_IOCTL_READ_TMR_SNAPSHOT`: read-only IFWI/VRAM/scratch-register
  snapshot, gated by the same display-qualified ID policy.

The driver creates a persistent `HaikuRdna4Device` owner for each published
PCI function. Opening the devfs node does not acquire the PCI function.
Mutating operations and node open are root-only. A module-unload preflight
retains the driver image if any owner cannot complete cleanup.

The PCI lease saves/restores the relevant PCI command state and maps the
validated BAR5 register aperture. The current path does not enable PCI bus
mastering.

## Not implemented yet

The following are still required before the device can be called a working
AMDGPU display driver:

1. Connect staged SOS/TA firmware to the persistent owner and implement a
   version-correct, failure-safe PSP boot transaction.
2. Initialize NBIO, PSP, SMU, GMC, GFX, SDMA, VCN and DCN/DMUB IP blocks using
   matching upstream IP-version-specific sequences and firmware selectors.
3. Implement VRAM/GTT/GPUVM management, BO allocation/placement, page tables,
   eviction, CPU mappings and synchronization.
4. Implement interrupt handling, rings, fences, scheduling, GPU submission,
   timeout handling, reset and recovery.
5. Complete DCN401 resource-pool construction, DMCUB, clocks, pipes, planes,
   stream/link encoders, PHY programming, HPD, AUX/DDC, audio and atomic
   modesetting.
6. Connect DP 2.1b UHBR and HDMI 2.1b/FRL training to real DCN401 PHY/FEC/video
   operations; the portable protocol coordinators alone do not drive hardware.
7. Implement the live Haiku accelerant, shared framebuffer/scanout lifetime,
   mode enumeration, Screen/app_server integration, DPMS and vblank.
8. Add VCN media, power/thermal, suspend/resume, RAS and optional compute,
   virtualization and multi-GPU features as separate qualified stages.

## References

See `docs/rdna4/amdgpu-pro-feature-pci-id-audit.md` for the AMDGPU versus
AMDGPU-PRO feature split, PCI-ID reconciliation, current Haiku feature gaps
and source references.

No undocumented register offsets, PSP packet layouts, firmware offsets or
board-specific connector assumptions should be invented. Port them from the
matching upstream AMDGPU IP-version implementation and validate against
public hardware documentation and actual Navi48 hardware.
