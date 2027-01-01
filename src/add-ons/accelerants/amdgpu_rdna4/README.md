# RDNA4 / DCN401 Haiku driver work

This directory is an isolated, out-of-tree-style development area inside the
Haiku source tree for the AMD RDNA4 display/accelerant work. It intentionally
does not reuse the legacy `radeon_hd` shared-info ABI or AtomBIOS structures.

## Current foundation

- `docs/rdna4/full-driver-completion-roadmap.md`: phase-by-phase completion gates from the current probe foundation through PSP, ASIC/IP initialization, DCN401/DMUB, Haiku accelerant integration, and advanced features. This is the authoritative remaining-work checklist.

- `docs/amdgpu_reference_baseline.md`: reviewed Linux AMDGPU 7.4 mainline / 7.3.11 stable / 6.18.71 LTS and AMD Radeon Software 26.17 / AMDGPU-PRO 25.Q3 reference baseline, with Navi48/DCN401 implementation boundaries.
- `docs/dcn401_completion_audit.md`: block-by-block DCN 4.0.1 completion audit, current implementation boundary, missing hardware subsystems, staged bring-up plan, regression watch and acceptance criteria.
- `docs/rdna4/amdgpu-pro-feature-pci-id-audit.md`: AMDGPU versus AMDGPU-PRO feature split, shared kernel PCI-ID model, Haiku PCI-ID inventory, probe-only gating correction and remaining feature gaps.
- `docs/rdna4/psp-14-firmware-selection-baseline.md`: pinned Linux v6.16 PSP 14.x SOS/TA firmware naming, kicker variants, MP0 revision selection and Navi48 qualification requirements.
- `docs/dcn401_resource_pool_dmcub_porting.md`: upstream DCN401 resource-pool and hardware-sequencer architecture, DMCUB lifecycle, PHY ownership hazards, transactional modeset design and hardware-enable test gates.

- `display/dcn401/dcn401_modeset_transaction.h/.cpp`: failure-safe single-pipeline modeset transaction coordinator. It validates before mutation, records attempted stages, and rolls back stream/link/pipe/clocks in reverse order even when a forward stage partially fails. It is backend-neutral and is not yet connected to real DCN401 register or DMCUB operations.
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
  `HaikuRdna4Device` provides the reusable PCI/TMR/IP-Discovery/AUX
  lifecycle; the probe driver now creates a persistent owner per PCI function
  and exposes explicit PCI acquire/release and read-only TMR snapshot ioctls
  for the 7550 display-qualified target. Full display bring-up remains absent.
  Board AUX
  routing, pad mux and HPD remain outstanding. DCN401 sets AUXN/AUXP impedance-calibration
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
- `kernel/device_abi.h`: fixed-width ABI v1.4 device/shared-info structures,
  shared framebuffer-area descriptor, explicit PCI lease/state/TMR snapshot
  ioctls and major/minor/size compatibility validation. Shared-area ownership,
  live display state and accelerant dispatch remain outstanding.
- `kernel/discovery_tmr.h/.cpp`: resolves the AMD discovery TMR location
  from a valid default VRAM signature, PSP-published driver scratch registers,
  or ACPI system-memory fallback. It validates address arithmetic and memory
  bounds but does not read VRAM, map system memory or issue PSP mailbox calls.
- `kernel/discovery_bootstrap.h/.cpp`,
  `kernel/discovery_registers.h/.cpp` and
  `kernel/haiku_discovery_registers.h/.cpp`: decode/read early AMD IFWI,
  VRAM-size and PSP scratch registers before IP Discovery parsing, including
  the VF `RCC_HW_DEBUG` fallback.
- `kernel/haiku_vram_access.h/.cpp`: exposes bounded CPU reads/writes
  over the shared MM_INDEX lock and rejects accesses outside allocated,
  non-TMR VRAM ranges. This is a correctness/bring-up path, not a high-
  performance scanout mapping.
- `kernel/vram_allocator.h/.cpp` and
  `kernel/haiku_vram_reservation.h/.cpp`: fixed-capacity VRAM range
  allocation with explicit TMR reservations and a semaphore-serialized Haiku
  provider. It manages address ranges only; VRAM mapping/controller setup is
  separate. System-memory scratch TMR still requires a physical-range provider.
- `kernel/vram_mm_index.h/.cpp`: implements the AMD 64-bit MM_INDEX/MM_DATA
  VRAM read path, including lock and address-window handling.
- `kernel/haiku_discovery_tmr_reader.h/.cpp`: reads VRAM through MM_INDEX,
  maps ACPI/system TMR ranges read-only, and delegates reservation to an
  injected memory-manager provider.
- `kernel/tmr_reservation.h/.cpp`: a per-device early-probe registry that
  validates and retains the firmware-owned VRAM TMR range, rejects duplicate
  or system-memory claims, and exposes the retained range for the future VRAM
  allocator. It is not a general-purpose VRAM allocator reservation yet.
- `kernel/discovery_acquire.h/.cpp`: coordinates TMR resolution,
  reservation, VRAM reads or read-only system-memory mapping, parser
  validation and rollback on failure. The Haiku VRAM reader and ACPI mapper
  are implemented; TMR reservation remains an injected memory-manager
  provider, and the probe driver does not yet call the acquisition path.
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
  unreserving. It never enables bus mastering. The probe driver's explicit
  acquire/release ioctls use this lease for display-qualified 7550 only.
- `kernel/haiku_discovery_registers.h/.cpp`: constructs the zero-base global
  register window used by the TMR snapshot reader from the already mapped BAR5
  aperture. It can also own a mapping when used standalone; the top-level
  device lifecycle supplies its PCI-leased mapping.
- `kernel/haiku_discovery_tmr.h/.cpp`: read-only, page-aligned mapping helper
  for ACPI-reserved system-memory TMR regions. VRAM reads are handled by the
  separate MM_INDEX reader; TMR reservation is delegated to the injected
  memory-manager provider.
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
  reports fixed-width device information. It creates persistent per-function
  owners and supports explicit, root-only PCI lease acquisition/release and a
  read-only TMR snapshot for the display-qualified 7550 ID. It does not enable
  bus mastering, reset the GPU, execute PSP firmware, initialize the full IP
  stack, modeset, or advertise a working accelerant. See
  `docs/kernel_probe_driver.md`.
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

Standalone host tests cover DCN401 modeset transaction rollback, DP 2.1 capabilities/link selection, native AUX
and E-EDID acquisition, EDID/CTA parsing, display mode policy, HDMI FRL and
SCDC handling, CPU renderer and Haiku hook adapters, ABI validation, PCI
classification/BAR validation, AMD IP Discovery/TMR bootstrap and acquisition,
MM_INDEX VRAM reads, Navi48 discovery registers, and DCN401 AUX MMIO. The
portable suite includes forty programs and runs with
`-Wall -Wextra -Werror`. GitHub Actions also syntax-checks the Haiku
probe driver, BAR5 mapping adapter, AUX device composition and protocol
sources against Haiku headers:
https://github.com/kenmays/haiku/actions/runs/52911169468.

The probe-only AMDGPU/RDNA4 kernel driver has its own Jamfile and is wired into
the graphics driver build. Reusable Haiku PCI ownership, memory-decode
save/restore, BAR5 mapping, global-register discovery, MM_INDEX TMR reading,
IP Discovery parsing and AUX-device composition classes are implemented, but
the probe driver does not instantiate that lifecycle. The VRAM range/TMR reservation provider is implemented, but system-memory
scratch TMR reservation, ACPI table discovery, VRAM/GTT mapping and management,
display resource construction, userspace accelerant and hardware initialization
remain unfinished. No GPU hardware initialization is performed by the
current probe driver.


ACPI/system-memory TMR discovery and reservation requirements are documented in
[`docs/acpi_tmr_discovery_reservation.md`](docs/acpi_tmr_discovery_reservation.md).
