# RDNA4 / Navi48 Haiku driver: full-completion roadmap

Status reviewed: 2027-01-01  
Development branch: `rdna4/dcn401-hdmi-frl-foundation`  
Initial hardware target: AMD Navi48 / gfx1201 / DCN 4.0.1, PCI ID `1002:7550`.

This is the engineering completion checklist for turning the current probe and
portable display foundation into a usable Haiku graphics driver. A component
being present as a parser, interface, fake backend, or host test does **not**
mean its hardware path is operational. Every milestone below requires the
specified integration and validation evidence.

## Current verified baseline

The branch currently has:

- PCI-ID classification and explicit display-candidate gating; 7551 and 7590
  remain probe-only.
- PCI BAR5 validation, explicit PCI lease acquire/release, persistent per-
  function owner lifecycle, state reporting, and read-only TMR snapshot.
- Firmware-reserved-memory validation, TMR resolution/acquisition helpers,
  MM_INDEX VRAM access, IP Discovery parsing, and DCN register-offset
  normalization.
- A kernel PSP 14.x standard SOS/TA firmware provider with a fixed path
  allowlist, root-owned/non-writable directory checks, bounded reads, and
  firmware ownership tokens. The provider now also rejects hard-linked files.
- Portable PSP container, handoff, DMA-layout, KM-ring, TA-session and
  bootloader-sequence components/tests. The bootloader now caps caller timeouts
  at 30 seconds and reports a distinct recovery-required result whenever a
  mailbox command may have reached PSP but completion is uncertain. This
  prevents a caller from treating a partial boot as a clean retry. These are
  not evidence of a connected PSP boot on Navi48.
- Portable DCN401 AUX MMIO, DP 2.1b capability/training helpers, I2C-over-AUX,
  E-EDID acquisition, EDID/CTA parsing, mode filtering, HDMI Forum capability
  parsing, SCDC/FRL coordination, and CPU 2D renderer/Haiku 2D hook adapters.
- A backend-neutral modeset transaction coordinator with rollback tests.
- PSP package builder, source-pinned to linux-firmware commit
  `cc116cc451f80e2e86847a67bcf0a8a26a96b4c0`, and host verifier tests.
  The package builder has not yet been run against a real checkout of that
  upstream commit; no real firmware lock hashes/sizes have been committed.

Latest confirmed portable workflow for commit
`b30e76163f623f79027f765a7685c94226a8b45e`:
- Push run 53196092383: success.
- Pull-request run 53196099611: success.
- The job includes the PSP package verifier test step and the probe kernel
  add-on syntax check. This is not a full Haiku image build, boot, or hardware
  test.

## Completion phases and exit gates

### Phase 0 — probe, ownership and safe resource access

**Status: portable foundations implemented; target-hardware qualification open.**

Remaining:
- Build the complete Haiku kernel and graphics add-on with the actual target
  architecture/toolchain and resolve any build-system integration gaps.
- Validate PCI enumeration, BAR5 sizing/mapping, command-register save/restore,
  lease exclusion, close/unload behavior and failure cleanup on a physical
  Navi48 system.
- Confirm the target firmware/BIOS exposes the expected BAR layout, TMR
  signature/scratch/ACPI path and memory attributes.
- Capture board/subsystem IDs, GPU revision, BAR map and kernel logs as test
  evidence. Keep 7551 and 7590 probe-only until separately qualified.

**Exit:** repeated cold boot, acquire/read/release cycles, and unload/reload
without resource leaks, stale reservations, GPU state changes beyond the
documented memory-decode lease, or kernel faults.

### Phase 1 — firmware package and PSP lifecycle

**Status: parser/provider and portable sequencing components exist; package
and hardware boot remain incomplete.**

Remaining:
- Build the package from a real linux-firmware checkout at the pinned commit.
  Verify the exact four blobs against Git blob IDs and SHA-256; confirm the
  license path and preserve the complete license and WHENCE provenance.
- Commit reviewed, generated firmware lock data; do not fabricate hashes.
- Add HaikuPorts/package recipe metadata (the Haiku source repository alone
  is not a firmware package manager). The builder and post-install verifier
  now exist; the recipe must install atomically to
  `/boot/system/data/firmware/amdgpu/`, establish root ownership and safe
  permissions, and invoke the verifier after install and upgrade.
- Test provider path traversal rejection, symlink and hard-link rejection,
  ownership/mode checks, short reads, file replacement/race behavior, cleanup,
  and repeated load/release on Haiku filesystems.
- Connect the existing PSP bootloader, DMA staging, mailbox and KM-ring
  components to the persistent device owner through a single bounded boot
  transaction. The portable loader now caps each polling timeout at 30 seconds
  and returns the RecoveryRequired status if a mailbox command may have reached
  PSP but completion is uncertain. A hardware recovery/reset policy is still
  required; callers must not blindly retry that state.
- Implement and review the actual hardware prerequisites: PSP reset/enable
  sequencing, DMA-visible staging allocation and address constraints,
  mailbox readiness/status, timeout handling, interrupt/polling strategy,
  firmware error decoding, retry policy, rollback and safe device shutdown.
- Confirm the selected MP0 IP version and instance from live IP Discovery on
  each board. Firmware availability is not proof that an image matches a
  board/stepping.
- Keep user-supplied staged firmware diagnostic-only until provenance and
  variant identity are authenticated.
- Follow-up ASIC reset-path audit against Linux commit
  `8565fdaad0c5e4dca8dff76488c5f4bb809ef85b`:
  `soc24_asic_reset_method()` selects MODE1 for MP1 IP 14.0.2/14.0.3.
  `soc24_need_reset_on_init()` is a separate dGPU policy check: a nonzero
  C2PMSG_81 sign-of-life value means the PSP sOS is already active and a reset
  is required before normal initialization. This is not a PSP bootloader
  retry rule.
- The generic Linux MODE1 wrapper is a whole-device operation: cache PCI
  configuration, disable PCI bus mastering, dispatch to SMU MODE1 reset when
  supported or PSP MODE1 reset otherwise, restore PCI configuration, wait for
  PSP bootloader readiness, then poll NBIO memory-size state until the ASIC
  leaves reset. A failure at any stage aborts recovery. Haiku has not ported
  this transaction, its bus-master exclusion, or the SMU/PSP reset backend.
  Therefore `RecoveryRequired` remains terminal for the current device
  session; no automatic retry or direct register reset is authorized.
- The same pinned Linux PSP 14.0 function table wires bootloader load,
  ring management and memory training callbacks, but has no `.mode1_reset`
  callback. The generic `psp_mode1_reset()` helper returns false/zero when
  that callback is absent. Consequently, the generic MODE1 wrapper's PSP
  fallback cannot be assumed to perform a reset for PSP 14.0.2/14.0.3.
  Navi48 recovery must first establish whether the matching SMU 14.x
  `amdgpu_dpm_is_mode1_reset_supported()` path is available and qualified;
  otherwise a separately documented hardware reset mechanism is required.
- Further SMU 14.0.2 source inspection found a concrete MODE1 backend:
  `smu_v14_0_2_is_mode1_reset_supported()` currently returns true with a
  TODO comment, and `smu_v14_0_2_mode1_reset()` sends
  `DEBUGSMC_MSG_Mode1Reset`; on success it marks MMIO unavailable and waits
  one second (50 seconds in emulator mode). This is an upstream implementation
  detail, not proof that every Navi48 board/MP1 stepping supports the command.
  Haiku must not copy the unconditional support predicate. It must qualify the
  live MP1 version, SMU firmware and command transport, quiesce DMA/PCI bus
  mastering, and keep MMIO disabled until a documented post-reset readiness
  sequence completes.
- Next reset research gate: trace the exact generic `psp_mode1_reset` command
  implementation, PSP KM-ring requirements, SMU reset support predicates,
  NBIO memory-size semantics and PCI config restore behavior for the target
  Navi48 board. Porting only the outer wrapper without these dependencies
  would be unsafe.

- Upstream PSP 14.0 sequence audit recorded against Linux
  `drivers/gpu/drm/amd/amdgpu/psp_v14_0.c` at commit
  `8565fdaad0c5e4dca8dff76488c5f4bb809ef85b`: C2PMSG_35 bit 31 is the
  bootloader-ready indication; C2PMSG_81 is the sOS sign-of-life register;
  C2PMSG_36 receives the staging GPU address shifted right by 20; C2PMSG_35
  receives each component command; and Linux waits 20 ms after the SOS command
  before waiting for C2PMSG_81 to change. The portable Haiku sequence models
  these as separate callbacks and includes the 20 ms delay. The Haiku hardware
  callbacks are not yet implemented, and the Linux source inspected here does
  not by itself establish the Navi48 reset/enable sequence or safe reset
  recovery policy. Do not infer either from this bootloader file.


**Exit:** on a qualified board, standard SOS/TA are loaded from the installed
package, PSP reaches the documented ready state, TA communication is bounded
and repeatable, failures time out and roll back safely, and reset/retry works.
Do not proceed to enabling GPU engines until this is met.

### Phase 2 — ASIC/IP block bring-up and memory foundation

**Status: discovery and early VRAM/TMR abstractions exist; full ASIC
initialization is not implemented.**

Implement in upstream AMDGPU dependency order, pinned to a reviewed kernel
release and exact Navi48 IP versions:

1. NBIO and interrupt handler (IH) initialization and safe register access.
2. SMU 14.x firmware, message transport, clocks, power gating, voltage/thermal
   telemetry, fan control policy, and reset dependencies.
3. GMC 12.x VRAM/GTT discovery, VRAM aperture and BAR policy, memory-controller
   setup, GART/GTT, GPU page tables/GPUVM, BO allocation, mapping, placement,
   eviction, pinning, and CPU cache/coherency rules.
4. Doorbells, fence/timestamp infrastructure, interrupt routing and device
   synchronization.
5. GFX12 and SDMA 7.x firmware, engine initialization, ring allocation,
   command submission, fences, preemption policy, timeout and reset/recovery.
6. VCN/JPEG firmware and engines after their memory, power and interrupt
   dependencies are stable.

Every register block needs IP-version gating, reset-state assumptions,
register access ownership, timeout/error paths and fake-backend unit tests
before hardware activation.

**Exit:** stable memory allocation/mapping and safe engine submission tests on
hardware; no unbounded waits; interrupt/fence completion and reset recovery
demonstrated. CPU-only unit tests do not satisfy this gate.

### Phase 3 — DCN 4.0.1 / DMUB display core

**Status: AUX/protocol components and modeset transaction abstraction exist;
the real resource pool, DMUB and display pipeline are not integrated.**

Remaining:
- Port and review the exact Navi48 DCN401 resource pool, IP capability tables,
  clock sources, DPP/OPP, HUBP, MPC, timing generators, stream encoders,
  link encoders, PHYs, DCCG, BIOS/ATOM dependencies, and pipe/resource
  allocation.
- Implement DMUB firmware package, loader, mailbox, service initialization,
  command submission, response/event handling, timeout and recovery.
- Validate DMCUB firmware revision and board compatibility independently of
  PSP firmware.
- Integrate HPD interrupt/debounce and connector discovery; board-specific
  connector-to-encoder/PHY routing must be described from validated board data.
- Implement real AUX hardware routing/pad mux, I2C-over-AUX, DDC, native AUX,
  E-EDID and hot-plug lifecycle.
- Implement source PHY training and link maintenance for DP 1.x/2.1b UHBR,
  source-side FEC, lane mapping/polarity, retimer/redriver handling, and
  rollback to lower rates or safe TMDS where supported.
- DP 2.1b work is now the active display priority. The detailed gap audit is
  in `src/add-ons/accelerants/amdgpu_rdna4/docs/dp21b_completion_audit.md`.
  Existing UHBR capability/link/training/FEC helpers are portable foundations,
  not a hardware link implementation. Immediate gates are per-connector
  ATOMBIOS/source-PHY capability qualification, AUX/HPD/board routing,
  LTTPR-aware bounded training and fallback, DCN401 PHY/link-encoder/FEC
  programming, and standards-correct mode bandwidth accounting.
- Implement HDMI TMDS and FRL source PHY setup, SCDC/DDC transport, FRL
  training, FEC, packet scheduling and fallback. Capability parsing and a
  generic FRL state machine are not enough.
- Add display audio engine programming, codec/ELD integration, audio clocks
  and hotplug lifecycle.
- Wire all operations into the transactional modeset coordinator, including
  reverse-order rollback for partially programmed hardware.

**Exit:** real monitor hotplug, EDID, mode enumeration, DP link training and
stable scanout on a qualified DP connector; separately, HDMI TMDS and FRL
qualification on verified HDMI boards/sinks. Test link loss, unplug, suspend,
training failure and rollback.

### Phase 4 — Haiku accelerant and app_server integration

**Status: CPU 2D renderer and hook adapters exist; there is no working
accelerant/scanout path.**

Remaining:
- Define and version the stable kernel/user shared-info ABI, ioctl contract,
  area ownership/lifetime, mmap permissions, synchronization and device
  removal semantics.
- Implement accelerant init/clone/close and device enumeration; do not expose
  hardware capabilities until their backend is genuinely active.
- Implement mode enumeration, set/get display mode, DPMS, hotplug notifications,
  vblank, retrace timing, cursor, palette/gamma/LUT, overlay and multi-head
  resource handling.
- Allocate and map scanout framebuffers with correct cache attributes,
  alignment, tiling/modifier, pitch, format and lifetime. Implement page-flip
  and atomic commit completion semantics.
- Connect Haiku Screen and app_server display configuration to the accelerant.
- Wire 2D fill, invert, blit, transparent blit and span hooks to hardware only
  after a validated engine path exists; retain the CPU renderer as fallback.
- Add suspend/resume, device removal, hotplug during modeset, and app_server
  restart handling.

**Exit:** Haiku boots with the accelerant selected for a qualified Navi48,
Screen can enumerate/configure modes, desktop scanout is stable, apps redraw
correctly, hotplug and DPMS work, and CPU fallback remains available.

### Phase 5 — product quality and advanced capabilities

**Status: not started / not qualified.**

- Power management, runtime suspend/resume, thermal/fan policies, clock
  management and power-gating transitions.
- GPU reset, RAS/error reporting, fault containment and recovery.
- Multi-monitor, MST (if supported by the target topology), high refresh,
  HDR, color formats, DSC, audio, cursor and overlay qualification.
- VCN encode/decode/JPEG and Haiku media-framework integration.
- Performance tuning, bandwidth/latency tests, memory pressure, long-duration
  stability, stress testing and regression tracking.
- Broader PCI IDs only after independent ASIC, firmware, display IP, board
  routing and hardware validation.
- Compute (GFX12 queues, KFD-equivalent interfaces, OpenCL/HIP), SR-IOV/VF,
  SVM, multi-GPU/XGMI and enterprise RAS are separate advanced projects, not
  prerequisites for the first stable display driver.

**Exit:** documented feature matrix by board, connector, mode, color format,
refresh rate and firmware revision; reproducible test logs; no known data-loss,
hang, resource leak or unsafe teardown defects.

## Cross-cutting requirements

- Pin every upstream reference (Linux AMDGPU, AMD DC, firmware, register
  headers and specifications) to an immutable release/commit. Record the exact
  source file and IP version used for each port.
- No register programming based only on guessed offsets or a neighboring DCN
  generation. Use Navi48/DCN401-specific tables and hardware validation.
- All hardware waits must be bounded; every resource acquisition has a
  matching teardown and fault-injection test.
- Keep the probe-only state as the default until the complete capability chain
  for the relevant feature is validated.
- CI must cover portable parsers/state machines, ABI layouts, fault injection,
  Haiku add-on syntax/build, and package validation. CI success never substitutes
  for boot/hardware tests.
- Maintain a board test matrix including PCI/subsystem IDs, GPU/MP0/DCN/DMUB
  revisions, firmware hashes, connector map, display sink, cable/retimer,
  modes, link rate, FEC/DSC, audio and test result.
- Security review covers user/kernel trust boundaries, root-only privileged
  ioctls, firmware provenance, DMA address validation, MMIO bounds, memory
  ownership, and teardown races.

## Definition of “full completion”

The first complete driver milestone is **stable 2D desktop display on Navi48**:
PSP and required firmware initialized, memory and display engines initialized,
real DCN401 DP/HDMI path operational, a Haiku accelerant owns scanout and modes,
Screen/app_server works, CPU fallback remains, and hardware stress/recovery
tests pass.

A fully feature-complete AMDGPU-class port is substantially larger: GFX/SDMA
execution, VCN/JPEG, advanced power/RAS, multi-head/HDR/DSC/audio, and optional
compute/virtualization features. These should be tracked as separate releases,
not silently folded into the first desktop milestone.
