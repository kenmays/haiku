# AMDGPU reference baseline for RDNA4 / DCN401

Reference review date: 2026-12-31.

## Version selection

Use the upstream Linux AMDGPU implementation as the primary behavioral and
hardware-programming reference.

- Linux mainline: 7.4 (kernel.org release listing, 2026-12-20).
- Latest stable series at review time: 7.3.11 (2026-12-23).
- Long-term stable comparisons: 6.18.71 (2026-12-23), 6.12.124 (2026-12-30), 6.6.167 (2026-12-30) and 6.1.197 (2026-12-30).
- AMD Radeon Software for Linux: 26.17 (2026-11-18). This is AMD's packaged
  open-source graphics stack and is useful for cross-checking firmware,
  supported product families, packaging, and release-specific regressions.
- AMD Software: PRO Edition for Linux: 25.Q3 (2025-07-17). AMD identifies
  25.Q3 as the final release containing PRO driver components and says no
  further PRO-component releases are planned. Its package reports AMDGPU
  and AMDGPU All-Open base driver 25.10.

The Linux 7.4 mainline tree is the newest upstream reference, not a claim that
7.4 is the latest stable production kernel. For compatibility behavior, check
the stable 7.3.y and LTS 6.18.y branches as well. Record the exact commit SHA
when copying or adapting any algorithm or register sequence.

## What each reference is authoritative for

### Upstream Linux AMDGPU

Primary source for:

- PCI device matching and ASIC/IP-version discovery.
- IP Discovery parsing, per-IP instance enumeration and register offsets.
- PSP firmware selection, validation, boot sequencing, mailbox and ring
  protocols.
- VRAM/GTT/GART management, GPU page tables, buffer objects and DMA.
- GFX, SDMA, MES, interrupt, reset and power-management sequencing.
- Display Core (DC), DCN 4.0.1 resource construction, link encoders, AUX,
  DDC, PHY programming, link training, FRL/TMDS and scanout.
- Firmware filename conventions and the separation between firmware blobs,
  kernel code and user-mode graphics drivers.

Relevant upstream source areas to inspect when implementing the equivalent
Haiku subsystem include `drivers/gpu/drm/amd/amdgpu/` and
`drivers/gpu/drm/amd/display/`. The exact Linux implementation is a behavioral
reference; Linux DRM/KMS, TTM, dma_fence, workqueue, runtime-PM and PCI helper
APIs must not be copied as if they were Haiku APIs.

### AMD Radeon Software for Linux 26.17

Use as a secondary release/package reference. AMD's 26.17 package covers the
RX 9000 family and its release notes identify supported Linux distributions.
The 26.17 notes specifically add high-bandwidth HDMI (including audio),
FreeSync/variable refresh, advertised 8K modes, display color-range handling,
HDR/SDR switching, lower idle display power, hardware cursor handling,
additional overlay planes, video scaling/color conversion and GDDR7 reporting.
These are useful externally observable feature references for the Haiku
implementation, but they do not substitute for the upstream source-level
register and sequencing reference. AMD describes its Linux GPU drivers as open
source and integrated into distributions, and recommends distribution-provided
drivers for many common use cases.

### AMD Software: PRO Edition 25.Q3 / AMDGPU-PRO

Treat PRO as a legacy professional user-space/package reference, not as the
primary Navi 48 kernel implementation source. The 25.Q3 release notes state
that it is the final release with PRO driver components, and list RDNA1/RDNA2
as the final architectures supported by those PRO components. The package's
AMDGPU/All-Open base driver is 25.10. Its known-issue section mentions Navi48
on one Ubuntu 24.04.2 / kernel 6.11.029 configuration, but that isolated issue
does not establish the PRO component stack as the authoritative RX 9000
implementation.

Do not assume that the proprietary PRO OpenGL/OpenCL/Vulkan user-space
components are portable, required, or suitable for Haiku. For a Haiku
accelerant, the relevant architecture is the native kernel/device ABI plus
Haiku app_server interfaces; a future Mesa port is a separate user-space
project.

## RDNA4 / Navi48 implications

1. Keep Navi48 / gfx1201 / DCN4.0.1 identification separate from other
   RDNA4 products. Do not infer board connector routing, PHY availability,
   maximum DP rate, or HDMI FRL rate from the ASIC PCI ID.
2. Match PSP firmware selection to the discovered MP0 IP version and reject
   unsupported variants. Validate the SOS and TA containers before ownership
   transfer. The current flat handoff carries a caller-asserted kicker bit but
   no filename or signed variant binding; it therefore cannot prove that the
   supplied blobs are the selected variant. Firmware authenticity/signature
   policy is separate from structural validation and must not be implied by a
   successful parser.
3. Treat the DMCUB firmware for DCN4.0.1 as a distinct required firmware
   dependency. Validate the exact filename, content and packaging rather than
   accepting a symlink or fallback merely because a similarly named firmware
   file exists.
4. Use upstream DC code and the relevant DCN4.0.1 register definitions for
   display resource and PHY programming. Do not transplant older DCE/DCN
   register sequences where DCN4.0.1 has different behavior.
5. Use Linux driver behavior to cross-check sequencing and error handling,
   then implement Haiku-native ownership, locking, memory allocation, DMA,
   interrupts and app_server integration. Do not enable bus mastering or issue
   PSP boot commands until all DMA mappings, firmware ownership and teardown
   paths are proven safe.

## Current Haiku branch boundary

The current Haiku branch contains portable protocol parsers, validators,
state machines, AUX/EDID handling, CPU rendering and a probe-only kernel
driver. Its PSP firmware staging and per-device firmware-adoption API are
foundational only; the handoff's kicker bit is an untrusted caller assertion,
not cryptographic or filename-based proof of the blob variant. The probe driver does not yet instantiate
`HaikuRdna4Device`, acquire IP Discovery through the complete device
lifecycle, transfer staged firmware into that persistent device, boot PSP,
or initialize GPU engines. No hardware bring-up or physical Navi48 validation
is claimed.

## Sources

- Linux kernel release status and current mainline/stable/LTS versions: https://www.kernel.org/
- Linux AMDGPU documentation: https://docs.kernel.org/gpu/amdgpu/
- AMD hardware component/IP version table:
  https://docs.kernel.org/gpu/amdgpu/amd-hardware-list-info.html
- AMD Radeon Software for Linux downloads and version 26.17:
  https://www.amd.com/en/support/download/linux-drivers.html
- AMD Radeon Software for Linux 26.17 release notes (including display-feature updates):
  https://www.amd.com/en/resources/support-articles/release-notes/RN-AMDGPU-UNIFIED-LINUX-26-17.html
- AMD Software: PRO Edition 25.Q3 release notes:
  https://www.amd.com/en/resources/support-articles/release-notes/amd-software--pro-edition-25-q3-for-linux-release-notes.html
