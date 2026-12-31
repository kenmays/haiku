# RDNA4 / DCN401 Haiku driver work

This directory is an isolated, out-of-tree-style development area inside the
Haiku source tree for the AMD RDNA4 display/accelerant work. It intentionally
does not reuse the legacy `radeon_hd` shared-info ABI or AtomBIOS structures.

## Current foundation

- `display/hdmi/frl_link.h/.cpp`: portable FRL candidate validation and
  least-demanding-link selection.
- `display/hdmi/hdmi_forum_caps.h/.cpp`: bounds-checked CTA HDMI Forum VSDB
  parsing for SCDC, max TMDS character rate, and FRL sink capability. Newer
  FRL16/20/24 sink codes are capped at FRL12 by this implementation.
- `display/dp21/dp21_caps.h/.cpp`: DisplayPort 2.1b UHBR10/UHBR13.5/UHBR20
  capability intersection across source, sink and reported cable capability.
- `display/dp21/dcn401_aux_backend.h/.cpp`: bounded AUX engine transaction
  adapter with poll timeout, invalid reply-length rejection, and reset cleanup.
- `display/dp21/dcn401_aux_mmio.h/.cpp`: register-index-level DCN401 AUX0–AUX3
  engine implementation using the verified DCN 4.1.0 register indices and
  masks for ownership, reset, FIFO submission, completion and reply extraction.
- `Dcn401AuxMmioWindow` implements the checked register-index translation
  `(dcnRegOffsets[baseIndex] + registerIndex) * 4` into a mapped BAR window,
  with bounds checks, alignment checks and ordered volatile 32-bit accesses.
  `kernel/haiku_mmio_platform.cpp` supplies BAR5 mapping and mutex/delay
  primitives, and `kernel/haiku_aux_device.cpp` composes the full AUX channel.
  The probe-only driver does not yet invoke this path because PCI ownership and
  real Navi48 IP-discovery offsets are not integrated. Board AUX routing, pad
  mux and HPD remain outstanding. DCN401 sets AUXN/AUXP impedance-calibration
  register indices to zero, so the reused DCE110 calibration sequence is
  intentionally not used.
- `renderer/accelerant_2d.h/.cpp`: adapts Haiku's inclusive rectangle,
  width-minus-one blit, and span-triplet conventions to the CPU renderer for
  fill, invert, screen-to-screen copy, transparent blits and fill-span hooks. See `docs/accelerant_2d_porting.md` for inclusive
  bounds, span layout and current app_server compatibility limits.
- `renderer/haiku_format.h/.cpp`: maps Haiku `B_RGB32` to opaque BGRA
  and `B_RGBA32` to alpha-aware BGRA, rejecting unsupported color spaces.
- `display/dp21/dp21_bringup.h/.cpp`: integrated UHBR bring-up order that
  prepares FEC before link training, trains TPS1/TPS2/TPS2_CDS, then enables
  FEC after the 7-us post-training guard; it rolls FEC back on training or
  enable failure.
- `display/dp21/dp_fec.h/.cpp`: DPCD FEC capability, two-phase sink/source FEC-ready preparation before link training and
  source enable after training (including the 7-us guard), W1C status clearing,
  bounded decode-enable/disable detection, and rollback. The source-side DCN401 FEC register
  implementation and link-training integration remain outstanding.
- `display/dp21/dp21_training.h/.cpp`: decodes UHBR lane symbol-lock and
  channel-EQ status, EQ/CDS interlane alignment, training-failure indication,
  per-lane TX FFE requests, and the DPCD 0x2216 training interval. The
  bounded trainer sequences UHBR TPS1, TPS2 and TPS2_CDS phases, applies sink
  FFE requests, enforces per-phase attempt limits, and disables training patterns
  on every exit path. PHY and AUX operations remain supplied by backend hooks.
- `display/dp21/dp_aux.h/.cpp`: backend-neutral native AUX and I2C-over-AUX
  transfers with 16-byte chunking, bounded DEFER retries, WRITE_STATUS_UPDATE
  after deferred/partial writes, partial-transfer draining, NACK handling, STOP cleanup, and checksummed 128-byte E-EDID block reads and full declared extension acquisition.
- `display/dp21/edid_parser.h/.cpp`: validates EDID header/checksums, extracts
  base/CTA detailed timings, deduplicates timings, and records CTA VIC/native flags.
- `display/mode_policy.h/.cpp`: filters detailed timings against pixel-clock,
  resolution, refresh-rate and interlace constraints; orders preferred modes first.
- `renderer/cpu_renderer.h/.cpp`: portable CPU fallback for clipped fills,
  inversion, overlap-safe same-format copies, transparent color-key copies,
  and straight-alpha source-over compositing across RGBA8888, BGRA8888 and
  opaque BGRA8888 surfaces. It validates surface stride and backing allocation
  size. Shifted in-place alpha compositing is rejected rather than silently
  corrupting the source; use a temporary surface.
- `kernel/device_abi.h`: fixed-width ABI v1.1 device/shared-info structures,
  a shared framebuffer-area descriptor, and major/minor/size compatibility
  validation for the future kernel/accelerant boundary. The probe driver
  currently implements only the device-info ioctl; shared-area ownership and
  accelerant dispatch remain outstanding.
- `kernel/discovery_tmr.h/.cpp`: resolves the AMD discovery TMR location
  from a valid default VRAM signature, PSP-published driver scratch registers,
  or ACPI system-memory fallback. It validates address arithmetic and memory
  bounds but does not read VRAM, map system memory or issue PSP mailbox calls.
- `kernel/discovery_bootstrap.h/.cpp`,
  `kernel/discovery_registers.h/.cpp` and
  `kernel/haiku_discovery_registers.h/.cpp`: decode/read early AMD IFWI,
  VRAM-size and PSP scratch registers before IP Discovery parsing, including
  the VF `RCC_HW_DEBUG` fallback.
- `kernel/vram_mm_index.h/.cpp`: implements the AMD 64-bit MM_INDEX/MM_DATA
  VRAM read path, including lock and address-window handling.
- `kernel/haiku_discovery_tmr_reader.h/.cpp`: reads VRAM through MM_INDEX,
  maps ACPI/system TMR ranges read-only, and delegates reservation to an
  injected memory-manager provider.
- `kernel/discovery_acquire.h/.cpp`: coordinates TMR resolution,
  reservation, VRAM reads or read-only system-memory mapping, parser
  validation and rollback on failure. Platform memory/PSP operations are
  injected; this is not yet a Haiku PCI/PSP implementation.
- `kernel/ip_discovery.h/.cpp`: bounds-checked AMD IP Discovery binary
  and table parser for binary header versions 0–2 and IP Discovery table v4.
  It verifies signatures and checksums, validates die/record bounds, and
  extracts IP hardware IDs, instances, IP versions, variants and 32/64-bit
  base-address arrays. It maps logical `DCE_HWIP` to `DMU_HWID=271` for
  display-instance lookup and normalizes its base addresses into DCN register
  offsets using AMDGPU's low-30-bit rule for 64-bit records. It consumes an
  already-acquired discovery binary; PSP, TMR/VRAM acquisition and board-level
  register-map validation are not implemented. See
  `docs/ip_discovery_porting.md`.
- `kernel/haiku_rdna4_device.h/.cpp`: top-level device lifecycle that
  reserves the PCI function, reads global discovery registers, owns the TMR
  reader, acquires/parses IP Discovery, derives DCN401 register offsets, and
  initializes the selected AUX engine. It releases the retained TMR reservation
  and AUX ownership before unmapping/unreserving. TMR reservation still
  requires an injected memory-manager provider. It is not used by the probe-only
  driver.
- `kernel/haiku_pci_device.h/.cpp`: provides a Haiku PCI reservation
  lease that saves PCI command state, enables memory decoding after reservation,
  maps validated BAR5, then restores only the memory-decode bit before
  unreserving. It never enables bus mastering and is not called by the
  probe-only driver.
- `kernel/discovery_registers.h/.cpp`: reads Navi48's global
  `RCC_CONFIG_MEMSIZE`, `RCC_HW_DEBUG`, `MP0_SMN_C2PMSG_33`, and
  `DRIVER_SCRATCH_0/1/2` registers through a zero-base MMIO window. It
  implements the bounded IFWI-ready poll, MiB-to-byte conversion, VF fallback,
  and scratch TMR snapshot; it does not read the VRAM signature or reserve/read
  the TMR itself.
- `kernel/haiku_discovery_registers.h/.cpp`: maps validated BAR5 and
  constructs the zero-base register window used by the TMR snapshot reader.
  The caller must establish PCI ownership and memory decode first; the
  probe-only driver does not instantiate it yet.
- `kernel/haiku_discovery_tmr.h/.cpp`: read-only page-aligned mapping of
  ACPI-reserved system-memory TMR regions. PSP scratch/VRAM TMR reservation and
  VRAM aperture reads intentionally return unsupported until their hardware
  ownership and memory-window paths are implemented.
- `kernel/haiku_aux_device.h/.cpp`: composes the mapped BAR5 window,
  IP-discovery-derived register offsets, selected AUX0–AUX3 engine, hardware
  transaction adapter and native DP AUX channel with ordered teardown. It is
  available for integration but is not activated by the probe-only driver.
- `kernel/haiku_mmio_platform.h/.cpp`: Haiku kernel adapter for mapping
  the validated BAR5 aperture and providing mutex/delay operations to the
  DCN401 AUX engine. BAR mapping includes physical-range overflow, page
  alignment and size checks. The probe-only driver does not invoke the helper.
- `src/add-ons/kernel/drivers/graphics/amdgpu_rdna4`: probe-only Haiku
  kernel add-on that enumerates supported PCI functions, validates BAR5 and
  reports fixed-width device information. It deliberately does not reserve
  the GPU, map MMIO, enable bus mastering, initialize hardware or advertise an
  accelerant. See `docs/kernel_probe_driver.md`.
- `kernel/pci_resources.h/.cpp`: validates the RDNA4 register MMIO
  aperture as PCI BAR5 (modern AMDGPU resource index 5), including memory
  resource type, size, alignment, address overflow and BAR width. It returns
  a checked physical range; mapping is a separate kernel operation and must
  follow PCI ownership and memory-decode setup.
- `kernel/device_probe_info.h/.cpp`: builds the versioned probe-only
  device-info ABI from PCI identity and BAR-validation state. It intentionally
  reports zero display capabilities, VRAM size and heads until hardware
  discovery succeeds.
- `kernel/pci_ids.h/.cpp`: PCI vendor/device identification for Navi 48
  `1002:7550`, Navi 48 AI PRO `1002:7551`, and Navi 44 `1002:7590`.
  Only `7550` is marked a display candidate; `7551` and `7590` remain
  probe-only until their board/display paths are independently validated.
  PCI IDs are cross-checked against the pciutils `pci.ids` database.
- `display/hdmi/scdc.h/.cpp`: portable SCDC register access helpers for sink
  version, TMDS scrambling, FRL rate/FFE configuration, update acknowledgements,
  status flags, and all four per-lane LTP requests. A real DDC transport remains
  outstanding.
- `display/hdmi/frl_training.h/.cpp`: bounded SCDC-driven FRL training
  coordinator with injected PHY pattern/FFE operations, FLT_READY/FLT_UPDATE
  polling, per-lane LTP handling, FFE requests, lower-rate requests and cleanup.
  Concrete DCN401 PHY programming, FEC enablement and video packet scheduling
  remain outstanding.
- The line-coded capacity helper applies 16b/18b coding only. It is an upper
  bound before FEC and FRL packet overhead. Callers must include those costs
  and an engineering margin in the requested budget. It must not be treated
  as a complete HDMI video-bandwidth calculator.

## Safety boundaries

- Do not advertise FRL because an EDID monitor name or marketing label says
  HDMI 2.1/2.1b. Parse the HDMI Forum capability data.
- Intersect source PHY, sink and cable/adapter capabilities.
- Do not infer the physical connector map or maximum FRL rate from the ASIC
  PCI ID; board routing and PHY wiring matter.
- Keep TMDS fallback available until FRL training, FEC and video are all
  verified.
- Do not program undocumented DCN401 registers from this portable layer.

## Project target

Initial hardware target: Navi 48 / DCN401 on a native HDMI connector.
Navi 44 remains gated on exact display IP and board validation.

## Build integration

Standalone host tests cover DP 2.1 capabilities/link selection, native AUX
and E-EDID acquisition, EDID/CTA parsing, display mode policy, HDMI FRL and
SCDC handling, CPU renderer and Haiku hook adapters, ABI validation, PCI
classification/BAR validation, AMD IP Discovery and TMR acquisition, and
DCN401 AUX MMIO. The portable suite includes twenty-seven programs and runs
with `-Wall -Wextra -Werror`. GitHub Actions also syntax-checks the Haiku
probe driver, BAR5 mapping adapter, AUX device composition and protocol
sources against Haiku headers:
https://github.com/kenmays/haiku/actions/runs/52907420344.

The probe-only AMDGPU/RDNA4 kernel driver has its own Jamfile and is wired into
the graphics driver build. The Haiku AUX wrapper composes the mapped BAR5,
discovery-derived offsets and DP AUX channel, but neither is activated by the
probe driver. A userspace accelerant target, full PCI ownership/device
lifecycle, PSP/TMR hardware acquisition, VRAM/GTT management, display resource
construction and hardware initialization remain unfinished. No GPU hardware
initialization is performed by the current probe driver.
