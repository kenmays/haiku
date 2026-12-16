Haswell 8086:0412 Driver and Accelerant Completion Audit
=========================================================

CPU-only 2D update (2026-12-04)
--------------------------------

This audit predates the CPU-only 2D pivot. Its P1 BCS implementation and
acceptance criteria are historical, not the current driver design. The current
8086:0412 path uses synchronous CPU framebuffer copy, fill, invert, and span
operations; it no longer allocates or exposes a BCS ring, completion page, or
BCS sequence-publication ioctl. Initialization fails closed and pins the GGTT
if a BCS ring is found enabled by a previous driver instance. The CPU raster
helpers have dedicated regression tests, but this pivot has not yet been
build-validated or hardware-validated. The remaining audit sections should be
read with that change in mind.


Scope
-----

Target: Intel Haswell integrated graphics, PCI ID 8086:0412 (HD Graphics 4600).
Branch reviewed: work/haswell-0412-2d-foundation.
Review basis: source inspection of the branch at d19df6544d0a66f715ab4f9e4dc7256fc29f9104.
This is a source-level completion audit, not a build, runtime, or hardware-validation report.

Status vocabulary
-----------------

* Implemented (source): a code path exists; it is not thereby proven correct.
* Partial: a code path exists but important functionality or error handling remains.
* Outstanding: implementation or validation is still required.
* Hardware gate: cannot be closed without testing on a real Haswell device.

P0 - Display mode-setting must report real success/failure
-----------------------------------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/mode.cpp
* src/add-ons/accelerants/intel_extreme/Ports.cpp
* src/add-ons/accelerants/intel_extreme/Pipes.cpp

Findings:
* intel_set_display_mode() logs a failed Port::SetDisplayMode() but continues and
  eventually returns B_OK. This can report a successful mode change when a
  connected output failed to program.
* DigitalDisplayInterface::SetPipe() explicitly assumes the BIOS has already
  routed the port and does not program or verify the DDI/transcoder selection.
* DisplayPort::SetPipe() also documents an unimplemented route-selection path.
* Pipe::ConfigureClocks() contains a FIXME that assumes pipe A uses transcoder A
  and pipe B uses transcoder B.
* Port::SetPipe() rejects reassignment after its first assignment.

Required work:
* Define transactional modeset behavior: collect per-output errors, do not report
  success when the selected output failed, and restore or retain a known-good
  display state on failure.
* Implement or explicitly constrain Haswell DDI/transcoder routing. Read back
  and validate the selected DDI port, transcoder, pipe, and PLL mapping.
* Remove assumptions that only hold for a BIOS-preconfigured single display.
* Add tests for failed port programming, route mismatch, and rollback.

Acceptance:
* Every advertised output mode returns success only when the relevant pipe,
  transcoder, port, PLL, and plane are programmed and verified.
* Failed modesets return an error and leave a known-good mode or a safely disabled
  output; they do not silently return B_OK.

P1 - BCS 2D engine and memory lifetime
--------------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/engine.cpp
* src/add-ons/accelerants/intel_extreme/mode.cpp
* src/add-ons/accelerants/intel_extreme/memory.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp
* headers/private/graphics/intel_extreme/haswell_blt_validation.h
* src/tests/add-ons/accelerants/intel_extreme/HaswellBlitterFenceTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/HaswellBlitterValidationTest.cpp

Implemented in source:
* Dedicated Haswell BCS ring selection and BCS post-sync completion sequence.
* Every Haswell BCS batch appends a hardware MI_FLUSH_DW completion record.
* The kernel records each completion target before the corresponding ring tail
  is exposed to hardware; a crash in that interval therefore causes a safe
  timeout/pin rather than an untracked in-flight batch.
* Teardown now requires both completion proof and a readback-confirmed disabled
  BCS ring before unmapping the GGTT aperture; either uncertainty pins it.
* Failed aperture unmaps during normal teardown or partial initialization
  mark the device pinned. Driver module unload retains pinned device state and
  GART/PCI module references, making the reset/power-cycle quarantine survive
  unload.
* Kernel publication validates that the BCS ring, completion page, and
  active framebuffer resolve to registered GGTT allocations with sufficient
  size; ring/fence offsets and the framebuffer base/offset relationship are
  checked before accepting a sequence.
* Conservative allocation retirement sequence tracking for every live registered
  GGTT allocation that could be named by a BCS packet.
* Kernel-side free serialization against both the accelerant engine lock and
  the BCS ring lock; retirement cannot overtake an in-progress command batch.
* Undersized allocation/free/publication ioctl structures are rejected
  before user copies; a truncated BCS publication marks the sequence stream
  untrusted and forces subsequent frees/teardown to fail closed.
* The kernel allocation registry distinguishes client-freeable allocations from
  kernel-owned ring, fence, cursor, status, and overlay allocations; the public
  free ioctl cannot release kernel-owned GGTT resources.
* Haswell BLT validation for linear surfaces and overlap coherency requirements.
* Mode changes serialize framebuffer replacement against BCS submissions.
* Unit tests cover fence-address/sample validation and BLT bounds, pitch, bpp,
  and eight overlap directions.

Outstanding:
* Complete the ring setup/teardown audit across every partial-init and
  failure path, including ownership cleanup for allocations made before the
  BCS ring becomes usable.
* Validate the pre-tail sequence-publication protocol with process termination
  injected both before and after the MMIO tail write.
* Verify command queue wraparound, guard space, batch termination, and ring
  disable/recovery after failed publication or timeout.
* Add kernel-side BCS command-stream validation so every packet address
  range is checked against a registered GGTT allocation. Current accelerant
  BLT constructors target the registered active framebuffer and the fence
  page, and all current kernel GART allocation paths use the registry wrapper,
  but the kernel does not yet parse and validate untrusted ring contents.
* Review CPU/GPU cache visibility for command data, completion writes, and CPU
  framebuffer accesses.
* Add a deterministic hardware exerciser that performs fills, invert, spans,
  copies, overlap cases, and compares framebuffer pixels against a CPU reference.
* Add stress tests for concurrent submissions, allocation churn, mode switches,
  timeout injection, and teardown.

Acceptance:
* Unit tests and clean builds pass.
* On 8086:0412, completion sequence advances for every submission; no allocation
  is reused before completion; pixel comparisons match; stress tests produce no
  timeout, hang, corruption, or leak.

P1 - Display pipe, plane, PLL, and watermark correctness
--------------------------------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/Pipes.cpp
* src/add-ons/accelerants/intel_extreme/Ports.cpp
* src/add-ons/accelerants/intel_extreme/mode.cpp
* src/add-ons/accelerants/intel_extreme/haswell_watermark.h
* src/add-ons/accelerants/intel_extreme/haswell_watermark_state.h
* src/add-ons/accelerants/intel_extreme/haswell_watermark_registers.h
* src/tests/add-ons/accelerants/intel_extreme/HaswellWatermarkTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/HaswellWatermarkStateTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/HaswellWatermarkRegisterTest.cpp

Implemented in source:
* Haswell watermark calculation/state/register helpers and unit tests exist.
* Haswell is excluded from legacy CPT watermark programming in Pipe::Enable().

Outstanding:
* Verify that the Haswell watermark state is actually calculated and programmed
  on every modeset path before enabling the plane.
* Audit primary-plane control, stride, surface, tiling, format, pipe routing, and
  posting-read/latch sequence against Haswell display documentation.
* Verify pixel clock/PLL limits and lock status; handle failed PLL lock as a
  modeset failure.
* Verify timing, bandwidth, plane allocation, and mode validation at all
  supported resolutions and refresh rates.
* Exercise single display and supported multi-display combinations.

Acceptance:
* Register readback and visible output match the selected mode; no plane underrun,
  blank screen, tearing, or invalid advertised mode.

P1 - DDI, DisplayPort, HDMI, VGA, EDID and DDC
---------------------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/Ports.cpp
* src/add-ons/accelerants/intel_extreme/FlexibleDisplayInterface.cpp
* src/add-ons/accelerants/intel_extreme/PanelFitter.cpp
* src/add-ons/accelerants/intel_extreme/Pipes.cpp
* src/tests/add-ons/accelerants/intel_extreme/EdidTest.cpp

Implemented in source:
* EDID read path uses ddc2_read_edid1().
* DDI code has AUX-I2C setup and a GPIO/DDC fallback for selected VBT cases.
* An EDID parser test target is present.

Outstanding:
* Validate AUX transactions, retries, timeout cleanup, GPIO fallback, and DDC
  pin selection on Haswell ports.
* Validate hot-plug detection and re-probe behavior.
* Validate EDID extension handling and malformed/missing EDID fallback modes.
* Verify Haswell DDI buffer enable, link training, lane count, link rate, transcoder
  selection, and panel power sequencing. Do not rely solely on BIOS-initialized
  links if cold initialization is claimed.
* Verify internal eDP and external DP/HDMI/VGA separately on actual hardware.

Acceptance:
* Each claimed connector detects, reads EDID when available, selects a valid mode,
  trains/enables the link, and recovers from disconnect/reconnect.

P1 - Cursor
-----------

Files:
* src/add-ons/accelerants/intel_extreme/cursor.cpp
* src/add-ons/accelerants/intel_extreme/haswell_cursor.h
* src/tests/add-ons/accelerants/intel_extreme/HaswellCursorTest.cpp

Implemented in source:
* Haswell cursor register mapping, allocation alignment/range validation,
  position encoding, clipping checks, ARGB conversion, and retire/restore paths.
* A cursor unit-test target exists.

Outstanding:
* Validate cursor base address alignment and allocation mapping on hardware.
* Exercise all edges/corners, negative coordinates, hotspot handling, rapid moves,
  shape replacement, hide/show, mode changes, and shutdown.
* Confirm cursor MMIO programming and latch/readback behavior for pipes A/B/C.
* Verify failure paths keep the cursor allocation pinned if disable cannot be
  confirmed.

Acceptance:
* Cursor operations are visually correct and repeated shape/mode/lifecycle changes
  do not leak or prematurely free cursor storage.

P1 - Sprite planes and overlay API
-----------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/sprite.cpp
* src/add-ons/accelerants/intel_extreme/overlay.cpp
* src/add-ons/accelerants/intel_extreme/haswell_sprite_format.h
* src/add-ons/accelerants/intel_extreme/haswell_sprite_lifecycle.h
* src/add-ons/accelerants/intel_extreme/haswell_sprite_program.h
* src/add-ons/accelerants/intel_extreme/sprite_validation.h
* src/tests/add-ons/accelerants/intel_extreme/HaswellSpriteFormatTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/HaswellSpriteLifecycleTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/HaswellSpriteProgramTest.cpp
* src/tests/add-ons/accelerants/intel_extreme/SpriteValidationTest.cpp

Implemented in source:
* Haswell native sprite allocation/layout, lifecycle states, A/B/C register
  program construction, route validation, vblank latch checks, and pinned-state
  behavior exist.
* Haswell exposes one conservative sprite overlay and advertises RGB32 and YCbCr422.
* The native path rejects unsupported scaling/clipping/features.

Outstanding:
* Verify actual A/B/C surface/control register programming and live-surface readback
  on hardware; pure register-image tests do not prove hardware routing.
* Verify exact supported YCbCr byte order, chroma alignment, stride, and color
  conversion against visible output.
* Test activation, hide, buffer switch, caller release, mode change, vblank timeout,
  and teardown with a live plane.
* Audit lock ordering between overlay allocation/release, sprite configure/hide,
  modeset, and accelerant teardown.
* Ensure overlay API constraints exactly match what the hardware path accepts.

Acceptance:
* Advertised overlay operations work on hardware; unsupported operations fail
  predictably; no client buffer is freed while SPR_SURFLIVE can still fetch it.

P2 - Legacy overlay compatibility
---------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/overlay.cpp

Findings:
* Non-Haswell legacy overlay allocation and release paths still contain explicit
  "TODO: locking!" comments.
* Haswell uses the separate native sprite path, so the legacy path should not be
  enabled for Haswell.

Required work:
* Either harden legacy overlay locking/lifetime for the generations that use it,
  or explicitly scope this completion target to Haswell and ensure the legacy path
  cannot be selected on Haswell.
* Validate legacy overlay state-buffer and flip sequencing on its supported GPUs.

P2 - Power management and recovery
----------------------------------

Files:
* src/add-ons/kernel/drivers/graphics/intel_extreme/power.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp
* src/add-ons/accelerants/intel_extreme/accelerant.cpp

Findings:
* intel_en_downclock() is limited to Sandy/Ivy groups, so Haswell does not receive
  this downclock path.
* The power code contains TODOs for idling each ring and waiting for PCODE mailbox
  readiness. It also reads gtPerfStatus but the broader power sequence has not
  been demonstrated on Haswell.
* A dedicated Haswell suspend/resume and engine-recovery acceptance path is not
  present in the inspected tests.

Required work:
* Define supported Haswell RC6/RPS policy; keep unsupported power controls disabled.
* Add bounded PCODE readiness checks before and after mailbox commands if that
  control path is enabled.
* Quiesce all active engines before entering low-power states and restore ring,
  display, cursor, sprite, and fence state after resume.
* Add suspend/resume, repeated sleep/wake, and GPU-hang recovery tests.

Acceptance:
* Power transitions never strand BCS, lose display state, or release active buffers.

P2 - Kernel/accelerant lifecycle and failure paths
---------------------------------------------------

Files:
* src/add-ons/accelerants/intel_extreme/accelerant.cpp
* src/add-ons/accelerants/intel_extreme/memory.cpp
* src/add-ons/accelerants/intel_extreme/engine.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp
* src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp

Outstanding:
* Exercise every partial initialization failure after lock, ring, area, aperture,
  and allocation-registry creation.
* Verify clone accelerant behavior while primary accelerant is changing modes or
  shutting down.
* Verify kernel device teardown waits for BCS retirement before unmapping/releasing
  GGTT resources on both successful and timed-out shutdown.
* Audit ioctl structure sizes, magic values, user-copy failures, arithmetic
  overflow, and invalid/double frees.
* Add fault injection for allocation failure, semaphore/lock failure, user copy
  failure, fence timeout, and failed MMIO readback.

Acceptance:
* No deadlocks, use-after-free, resource leaks, or unsafe GGTT reuse across primary,
  clone, device removal, or partial initialization.

Build, test and hardware release gates
--------------------------------------

The test Jamfile includes these Haswell targets:
* HaswellBlitterFenceTest
* HaswellBlitterValidationTest
* HaswellCursorTest
* HaswellPowerWellTest
* HaswellSpriteFormatTest
* HaswellSpriteLifecycleTest
* HaswellSpriteProgramTest
* HaswellWatermarkTest
* HaswellWatermarkStateTest
* HaswellWatermarkRegisterTest

The presence of a test target is not evidence that it has been built or run.

Release gates:
1. Build the kernel driver, accelerant, and all Intel accelerant tests from a clean
   Haiku tree.
2. Run all test binaries and record exact output.
3. Boot on the target PCI device and verify the detected device is 8086:0412.
4. Capture initialization, connector, modeset, BCS submission/completion, cursor,
   sprite, and teardown logs.
5. Run deterministic framebuffer pixel tests for every supported BLT operation.
6. Run display, EDID/DDC, cursor, sprite, vblank, mode-switch, allocation-churn,
   suspend/resume, and teardown stress tests.
7. Repeat with BCS disabled to verify safe fallback and truthful capability reporting.

Current conclusion
------------------

The branch contains significant Haswell-specific implementation and pure unit
tests, but it is not complete or release-validated. The immediate code-level
blockers are modeset error propagation and BIOS-assumed DDI/transcoder routing.
The highest-risk validation blockers are real BCS pixel/fence/lifetime testing,
display link and plane validation, and cursor/sprite retirement under mode changes.
No build, test binary, or physical 8086:0412 hardware test was performed as part
of this source audit.


Implementation update - modesetting and DDI routing
----------------------------------------------------

Commits through 15975164d0f568105c6084e64270bc7c4c362cee:

* Haswell DDI SetPipe now programs and reads back the per-transcoder DDI
  selection for ports B/C/D/E, and the dedicated eDP input selection for DDI A.
* PipePreference decodes the eDP input selector rather than treating the eDP
  transcoder's ignored DDI port-select field as a normal route.
* DDI A modesetting now addresses the dedicated eDP transcoder timing and M/N
  registers, independent of the source pipe.
* Haswell port clock selection is checked for a live LCPLL/SPLL/WRPLL source.
  For non-eDP routes, the matching A/B/C TRANS_CLK_SEL register is programmed
  and verified against the selected DDI port. Live route changes fail with
  B_BUSY. MST-style sharing is rejected because MST is not implemented.
* DDI modesetting checks the transcoder route, function enable, port clock,
  transcoder clock selection, and DDI buffer enable before proceeding. An
  inactive BIOS-preconfigured route returns an error instead of a false B_OK.
* The DDI M/N helper's status is propagated.
* The modeset loop now propagates port errors, rejects a modeset when no
  connected output accepts it, restores the previous mode and framebuffer on
  confirmed rollback, and retains allocations if rollback cannot be confirmed.
  Early allocation/validation failures restore DPMS and cursor state.

Still outstanding:
* Haswell cold-start PLL allocation/programming is not implemented. The current
  Haswell path still calculates WRPLL dividers without programming a WRPLL or
  selecting a new port PLL. It relies on an already enabled BIOS/firmware port
  clock and fails closed if no usable clock source is present.
* DDI_BUF_CTL enable sequencing, DisplayPort AUX link training/retraining,
  HDMI buffer/transmitter programming, panel power sequencing, and full
  transcoder/pipe enable ordering remain incomplete. The new checks intentionally
  do not claim these paths are implemented.
* No build, test binary, runtime, or physical 8086:0412 validation was performed
  for these changes. Register programming and rollback behavior still require
  build/test review and hardware testing.


Modesetting follow-up audit - Haswell clock ownership and transport
------------------------------------------------------------------

A source review of DigitalDisplayInterface::SetDisplayMode() and
_SetPortLinkGen8() identified additional cold-start blockers:

* The Haswell branch calls hsw_ddi_calculate_wrpll() but discards r2, n2,
  and p. No WRPLL1/WRPLL2 register programming, shared-PLL ownership,
  or PORT_CLK_SEL update is performed by this path.
* A live PORT_CLK_SEL source is only checked for an enable/lock indication.
  This does not prove that its frequency is correct for the requested mode,
  nor that changing it would be safe for another active port.
* The DP M/N helper currently begins with a fixed 270 MHz link reference for
  Haswell. The actual trained link rate and lane count must be part of the
  modeset state; a hard-coded rate is not valid for every DP/eDP link.
* The current DDI buffer check only verifies DDI_BUF_CTL_ENABLE. It does not
  establish that the required buffer configuration, training pattern, idle
  state, or link training sequence has completed.
* The modeset path still assumes firmware has already enabled the DDI
  function and buffer. This is a deliberate fail-closed limitation, not
  complete modesetting.
* PLL allocation must be shared across ports: WRPLL1/2 cannot be reprogrammed
  while another active port consumes them. A clock change also has a modeset
  trigger scope that can include every port/pipe using that source.
* Do not infer HDMI/DP mode solely from the requested pixel clock. The active
  PIPE_DDI_FUNC_CTL mode, VBT connector type, DP link configuration, and
  port-clock source determine the required clock and transport programming.

Required implementation sequence before claiming cold-start support:

1. Introduce a Haswell DDI clock-state object containing connector protocol,
   requested pixel clock, DP link rate/lanes when applicable, selected PLL,
   reference source, and encoded divider state.
2. Add shared WRPLL/SPLL/LCPLL allocation with explicit ownership/refcounts
   across all active ports. Reuse an identical programmed PLL; reject or
   coordinate reprogramming when another port depends on it.
3. Program PLL divider/reference fields only while the source is unused or
   after every dependent port has been safely quiesced. Poll the documented
   lock/ready condition with a bounded timeout and read back the programmed
   fields.
4. Program PORT_CLK_SEL and the corresponding TRANS_CLK_SEL only in the
   required modeset window; read back both and verify the source frequency
   matches the requested protocol and mode.
5. Implement DDI buffer preparation and protocol-specific sequencing:
   DP/eDP training through AUX with bounded retries and voltage/pre-emphasis
   updates; HDMI/DVI buffer/transmitter setup; and eDP panel power/backlight.
6. Program transcoder timings, M/N/TU, function control, and pipe enable in
   the documented order. On every failure, unwind in reverse order and
   preserve any old scanout or clock resources that may still be in use.

Until those steps exist, Haswell modesetting remains BIOS-assisted and cannot
claim arbitrary cold-start support. In particular, no new WRPLL programming
was added in this audit update. Source reference: Haswell Display PRM,
DDI/PLL programming and modeset-trigger sections; Linux i915 Haswell DDI
clock selection and shared-PLL handling are useful cross-checks, not a
replacement for the Intel PRM.


Overlay and sprite color-format audit - Haswell
------------------------------------------------

Source review of the native overlay path confirms the following implementation
scope:

* Haswell is routed away from the legacy overlay engine and into the native
  A/B/C sprite-plane implementation. The legacy overlay's locking TODOs apply
  to older generations, not to the Haswell dispatch path.
* The Haswell API advertises one conservative overlay and only B_RGB32 and
  B_YCbCr422. Allocation uses a 4 KiB-aligned graphics allocation, a 64-byte
  aligned stride, checked 32-bit allocation sizing, deterministic zero-fill,
  and checked free.
* B_RGB32 is little-endian B,G,R,X memory. It maps to the Haswell RGBX888
  format field with RGB_ORDER clear, i.e. the hardware BGRX interpretation.
  The high byte is ignored; this is not an alpha-blended RGBA overlay.
* Haiku GraphicsDefs.h defines B_YCbCr422 as Y0,Cb0,Y1,Cr0 and specifies
  video-range sample values. This matches the Haswell YUYV byte-order field.
  The sprite's default YUV range correction and BT.601 CSC are retained.
  The overlay API does not provide per-buffer BT.709 or full-range selection.
* Format tests now explicitly check BGRX ordering, YUYV byte order, and the
  default limited-range BT.601 control state. RGB15, RGB16, RGBA32,
  big-endian RGB32, and B_YUV422 remain rejected rather than inferred from
  bit depth or a superficially similar name.
* The native path constrains scaling to 1:1 and rejects clipping, nonzero
  source offsets, and feature flags. This is intentionally a restricted
  subset, not full legacy overlay feature parity.

Remaining overlay/color-format work:

* Candidate route, geometry, allocation layout, color-space mapping, and
  register image are now validated before the active sprite is retired. A
  rejected candidate therefore leaves the current overlay and its ownership
  metadata untouched. The old surface is disabled/latch-verified only after
  the replacement has passed validation.
* Add an end-to-end format test with known BGRX and YUYV test patterns and
  capture the resulting scanout on Haswell hardware. Confirm color bars,
  chroma pairing, BT.601 limited-range black/white levels, and byte order.
* Verify stride and source rectangle behavior for non-full-buffer 1:1 views,
  and verify all documented constraint alignments against the Haiku overlay
  caller.
* Exercise active-buffer replacement, failed replacement, release, hide,
  modeset, and teardown. Preserve the old surface allocation whenever
  SPR_SURFLIVE cannot be proven retired.
* Do not advertise additional formats (RGB15/16, RGBA, YVYU/UYVY/VYUY,
  YUV444, 10-bit, tiled, or scaled formats) until their API byte layout,
  register encoding, CSC/range behavior, and hardware output are separately
  verified.

Completion status:
* Format-to-register mapping and arithmetic/layout validation are implemented
  and have pure-source tests.
* Actual color fidelity, chroma ordering on a live plane, replacement failure
  behavior, and complete overlay lifecycle remain unvalidated on physical
  8086:0412 hardware. No build or test binary was run for this audit update.


Overlay replacement transaction follow-up
------------------------------------------

Commit f110ae86 moves Haswell sprite candidate validation ahead of retirement
of the currently active sprite. Invalid geometry, unsupported format, bad
stride/layout, route ambiguity, or register-image construction now returns
without disabling the existing overlay or clearing its lifecycle ownership.
Only a fully validated replacement proceeds to the old-surface disable/latch
transaction and new programming reservation. This is a source-level change;
the replacement/failure sequence still requires runtime and hardware testing.

Haswell sprite-plane strict Intel PRM compliance gate
=======================================================

Authority
---------

The normative source for this target is Intel, *2013 Intel Core Processor
Family (Haswell) Open Source Graphics PRM, Volume 11a: Display*, especially
section ``Sprite Plane`` (printed pages 231-233; PDF pages 231-233), together
with the register definitions and applicable Haswell errata. The Intel-hosted
manual is available at:

https://cdrdv2-public.intel.com/690989/intel-gfx-prm-osrc-hsw-display.pdf

This gate supersedes any informal claim that the current restricted sprite path
is fully compliant. The current source is **not fully compliant** and must not
be described as such until every mandatory requirement below is implemented,
covered by tests, and validated on Haswell hardware.

PRM requirements that the current path does not yet satisfy
-----------------------------------------------------------

* **Per-pipe sprite instances:** the PRM states that each display pipe has a
  sprite plane. The current accelerant exposes one device-global overlay slot
  and requires exactly one enabled pipe/connected owner. Implement independent
  A, B, and C sprite ownership, register programming, and retirement, subject
  to the actual device configuration and shared resource constraints.
* **Complete sprite register set:** audit and implement the applicable
  ``SPR_CTL``, ``SPR_STRIDE``, ``SPR_POS``, ``SPR_SIZE``, ``SPR_SURF``,
  ``SPR_LEFT_SURF``, ``SPR_OFFSET``, ``SPR_KEYVAL``, ``SPR_KEYMSK``,
  ``SPR_KEYMAX``, ``SPR_GAMC`` reference-point format, ``SPR_GAMC`` entries,
  ``SPR_GAMC16``, ``SPR_GAMC17``, and ``PLANE_SURFLIVE`` semantics. Registers
  not needed by a supported mode must be explicitly initialized to safe,
  documented values; reserved/MBZ/PBC fields must follow the PRM exactly.
* **Pixel-format coverage:** the PRM lists four YUV 4:2:2 byte orders
  (YUYV/UYVY/YVYU/VYUY), YUV 32-bit 4:4:4, RGB 32-bit 2:10:10:10 BGRX/RGBX,
  RGB 32-bit 2:8:8:8 BGRX/RGBX, RGB 64-bit 16:16:16:16 BGRX/RGBX, and RGB
  32-bit XR_BIAS 10:10:10. The Haiku API may expose only formats that can be
  mapped without ambiguity, but every exposed format must have exact byte-order,
  bit-field, alignment, stride, and color-pipeline validation. Unsupported API
  formats must be rejected before any active plane is changed.
* **Source key and gamma pipeline:** the current Haswell path now clears
  ``SPR_KEYVAL``, ``SPR_KEYMSK`` and ``SPR_KEYMAX`` before arming every new
  surface and before arming disable; ``SPR_CTL`` source-key and destination-key
  enables remain clear because the Haiku overlay contract exposes no keying.
  Unit coverage checks the register addresses, zero values, and disabled
  control bits. This is the neutral keying state, not implementation of the
  optional keying API. The control-bit definitions distinguish pipe gamma
  (``SPR_CTL`` bit 30) from the sprite's internal gamma LUT enable
  (``SPR_CTL`` bit 13). The register image intentionally enables pipe gamma
  while leaving internal sprite gamma disabled; the Haiku overlay API exposes
  no per-overlay gamma curve. The internal ``SPR_GAMC[0..15]``,
  ``SPR_GAMC16`` and ``SPR_GAMC17`` tables are therefore bypassed, not claimed
  as programmed. Their exact Haswell reset/initialization requirements and
  visible-output behavior remain an open PRM/hardware audit item.
* **YUV processing:** verify YUV range-correction enable/bypass and YUV-to-RGB
  CSC enable/bypass and matrix selection against the Haswell register
  definitions. Verify all supported byte orders and the expected sample range
  with known color bars on hardware.
* **Pipe-qualified retrace:** the kernel now publishes A/B/C vblank events
  through separate shared semaphores in addition to the legacy global retrace
  semaphore. Semaphore IDs are initialized to invalid before any partial driver
  initialization path, and all created semaphores are cleaned up on failure and
  teardown. Haswell sprite arm and retirement waits drain and consume only
  the selected pipe's event. The Haswell legacy interrupt path now enables and
  acknowledges Pipe C as well as A/B. This removes the prior false assumption
  that any enabled pipe's retrace can prove a selected sprite update. Runtime
  interrupt delivery, missed-event behavior, and multi-pipe stress remain
  unverified on hardware.
* **Atomic update and fetch retirement:** every update must follow the PRM
  double-buffer arming rule: program all dependent state, arm with the surface
  register as specified, wait for the correct pipe's update point, and verify
  the active state using the correct live-surface register. Never infer active
  scanout solely from first-stage register readback. Keep the old allocation
  pinned until the live plane demonstrably stops fetching it.
* **Addressing and geometry:** verify base-address alignment, stride encoding
  and limits, even-pixel constraints for YUV 4:2:2, source offsets, surface
  bounds, and any left-surface/stereo semantics that the implementation
  supports. Reject overflow and out-of-range values before MMIO.
* **Lifecycle and concurrency:** support independent simultaneous pipes and
  serialize modeset, overlay configure/hide, buffer release, power transitions,
  and teardown without lock inversion, stale ownership, or premature frees.
  A failure after MMIO begins must retain enough metadata to retire or pin every
  potentially scanned allocation.

Strict acceptance criteria
---------------------------

1. Every Haswell sprite register and field used by the implementation is
   traced to the Haswell PRM and has a documented reset/programming value.
2. Every advertised Haiku overlay operation and format has positive tests;
   every unsupported operation/format has negative tests proving rejection is
   side-effect-free.
3. Independent A/B/C planes work concurrently where the device/pipe routing
   permits, with verified routing and per-pipe vblank/latch tracking.
4. RGB and YUV test patterns match a CPU reference for all advertised formats;
   color key and gamma behavior match the API contract.
5. Reconfigure, replace, hide, release, modeset, timeout, pipe disable, suspend,
   and teardown tests show no tearing, stale fetch, use-after-free, corruption,
   deadlock, or leaked pinned allocation.
6. Clean Haiku builds and all relevant unit/integration tests pass.
7. On the actual 8086:0412 device, capture before/after register state and run
   visible-output tests for each pipe, format, and lifecycle transition. Hardware
   validation is a release requirement, not an optional exception.

Until all seven criteria pass, retain the status **PARTIAL / NOT FULLY
COMPLIANT**. Do not weaken this gate to accommodate an unimplemented feature.


Per-pipe overlay API feasibility review - 2026-12-03
---------------------------------------------------

The next implementation step is not a safe array-only conversion. Inspection of
the actual Haiku accelerant overlay entry points shows that the public callbacks
do not identify a target display pipe:

* intel_allocate_overlay() allocates one device-global token by atomically
  setting the single overlay_channel_used flag and incrementing the single
  overlay_token value.
* intel_overlay_count() reports one Haswell overlay.
* intel_configure_overlay() receives that token, buffer, window, and view,
  but no display/pipe selector.
* intel_haswell_sprite_configure() consequently infers the route from the
  connected ports and rejects ambiguous multi-pipe routing. The shared sprite
  ownership fields also describe only one active allocation.
* Buffer release and token release both retire the one global sprite owner.

This means that simply changing intel_overlay_count() to three, or adding
three state records while retaining the existing token/configure contract,
would create ambiguous ownership: the caller cannot say whether a token targets
pipe A, B, or C. Selecting a pipe by connected-port enumeration would silently
bind an overlay to an arbitrary display and is not an acceptable correctness
policy.

Required design decision before enabling concurrent A/B/C overlays:

1. Extend the overlay API contract to carry an explicit target display/pipe
   identity, including allocation/token ownership and configure/hide/release
   operations; or
2. Keep the Haswell public overlay count at one and retain fail-closed route
   validation until such an API extension is approved.

If the API is extended, the implementation must replace the single
overlay_channel_used/overlay_token and global sprite ownership tuple with
per-pipe token and lifecycle records. Each record must independently own its
allocation, stride, active/live surface, pending latch, retirement state, and
pin-on-uncertain-fetch status. Token validation must bind a caller to exactly
one pipe, and hide/release/modeset/teardown must affect only that pipe. Shared
register access remains serialized by accelerant_lock while the lifetime
state remains pipe-local.

No multi-pipe API or state conversion is claimed by this review. The existing
single-overlay behavior is intentionally retained rather than exposing three
channels with no reliable route identity. The per-pipe vblank semaphore work is
necessary infrastructure, but is not sufficient to establish independent
simultaneous sprite ownership.



Haswell overlay hook exposure correction - 2026-12-03
----------------------------------------------------

A review of hooks.cpp found that the native Haswell sprite implementation
was not reachable through the accelerant hook table: B_ALLOCATE_OVERLAY_BUFFER
classified all INTEL_FAMILY_SER5 devices as unsupported, which includes
Haswell, and the remaining overlay callbacks explicitly returned NULL for
INTEL_GROUP_HAS. This contradicted the Haswell-specific implementations in
overlay.cpp and sprite.cpp.

The hook table now exempts INTEL_GROUP_HAS from the legacy-generation
unsupported test and dispatches Haswell buffer allocation, buffer release,
constraints, token allocation/release, and configure callbacks to the native
sprite implementations. Other affected generations retain their previous
legacy-overlay exclusions and dispatch.

This correction exposes the existing conservative single-overlay path; it
does not add pipe selection to the public overlay ABI and does not establish
simultaneous A/B/C ownership. The existing route inference therefore remains
fail-closed when connected displays make the target ambiguous. Build, API
consumer, and physical 8086:0412 tests remain outstanding.

Pipe-qualified overlay extension contract - 2026-12-03
------------------------------------------------------

The hook audit confirms that the standard Haiku overlay ABI cannot express a
pipe target. The next API layer must therefore be opt-in and additive; the
existing callback IDs, function signatures, token behavior, and one-overlay
semantics must remain unchanged for existing clients.

The extension contract is:

* A version/capability query is required before a client uses any extension
  callback. Version 1 identifies the target by the Intel pipe enum values
  A=1, B=2, and C=3; ANY and D are invalid for Haswell sprite allocation.
* Allocation takes the requested pipe and returns an opaque token permanently
  bound to that pipe. The token must not be a pointer to clone-local storage.
  Its identity and generation must be validated against kernel/accelerant
  shared state on every operation, so stale tokens cannot become valid after
  reuse or clone teardown.
* Configure, hide, and release are pipe-qualified operations. A caller cannot
  change a token's pipe after allocation. A mismatched pipe/token pair returns
  B_BAD_VALUE without touching MMIO or another pipe's state.
* Buffer allocation remains separate from plane allocation. A buffer can only
  be freed after every pipe record which references it has completed verified
  retirement. A timeout or uncertain live-surface read pins the allocation;
  it must not be made reusable by invalidating the token.
* Per-pipe records must own independent lifecycle state, token generation,
  active buffer base/size/stride, pending surface latch, and retirement state.
  Register programming remains serialized by accelerant_lock, while waits
  use the selected pipe's vblank semaphore.
* The legacy API remains one-overlay and must not alias an extension-owned
  per-pipe token. Extension clients must not receive simultaneous-plane
  capability until A/B/C records and register/lifecycle paths are implemented
  and tested together.

Implementation sequencing is deliberately constrained:

1. Add versioned extension hook IDs and fixed-width public callback types.
2. Implement shared per-pipe token records and token-generation validation.
3. Refactor sprite configure/hide/retire to operate on one selected pipe record,
   without changing the legacy single-owner path.
4. Add tests for invalid pipe IDs, stale and cross-pipe tokens, simultaneous
   A/B/C ownership, isolated hide/release, failed latch, and buffer retirement.
5. Only then advertise concurrent per-pipe capability.

No extension hook or concurrent-plane capability is advertised by this
documentation-only contract. The current implementation remains one global
Haswell sprite owner; the existing standard hooks are reachable but cannot
select a pipe explicitly. This is a design checkpoint, not a completion claim.

Pipe-qualified extension ABI scaffold - 2026-12-03
--------------------------------------------------

The private overlay header now reserves a separate, non-overlapping hook-ID
range for a versioned Haswell pipe-qualified extension. It defines the
version query and fixed-width pipe/token callback signatures for allocate,
configure, hide, and release. The legacy overlay hook IDs and callback
signatures are unchanged.

The current implementation intentionally exposes only the extension-version
query on Haswell. That query returns version 0 (unavailable); all pipe
operation hooks return NULL. This is a fail-closed ABI scaffold, not an
advertisement of pipe-qualified operation. It prevents a client from treating
reserved identifiers as a functioning implementation.

The shared per-pipe token registry, generation/cookie validation, independent
sprite lifecycle records, and pipe-specific buffer retirement are still
unimplemented. In particular, the legacy global overlay token and
haswell_sprite_* owner tuple remain authoritative for the existing single
overlay. Do not enable extension version 1 until all of those operations are
implemented together and covered by tests.


Pipe-qualified token registry scaffold (2026-12-03)
--------------------------------------------------

The shared-info ABI now contains three independent Haswell overlay pipe
records, and ``haswell_overlay_pipe_state.h`` provides generation-safe,
opaque token allocation, validation, and invalidation primitives. The token
encodes a generation, a validated A/B/C pipe number, and a fixed tag; it is
not a pointer and is therefore safe to pass between accelerant clones.

This is scaffolding only. The helpers currently have no callers in the
accelerant, and the extension version query remains zero. The records are
not yet the source of truth for hardware ownership; the legacy global sprite
lifecycle remains active. The new record fields are zero-initialized with the
existing kernel shared-info initialization.

Remaining before enabling the extension:

* Wire allocation/release/configure/hide callbacks to the records while
  holding ``accelerant_lock``.
* Add independent per-pipe sprite lifecycle and buffer-reference accounting;
  do not alias the legacy global sprite state.
* Verify live-surface retirement per pipe before dropping a record's buffer
  reference; pin allocations on uncertain fetch state.
* Add tests for allocation uniqueness, stale-generation rejection, pipe
  mismatch, generation wrap, and invalidation only after retirement.
* Keep the extension version at NONE and all operation hooks unavailable
  until the complete lifecycle, builds, and physical A/B/C tests pass.

Locked reservation operations (2026-12-03)
------------------------------------------

The token scaffold now has internal accelerant-side reserve/release helpers.
Reservation accepts only the actual A/B/C pipe identifiers (``INTEL_PIPE_A``
through ``INTEL_PIPE_C``), indexes the shared record by ``pipe -
INTEL_PIPE_A``, and mutates it under ``accelerant_lock``. Release validates
the exact token and pipe and refuses to invalidate a record unless it is still
in the allocation-only state with no buffer or pending-surface reference.
The extension token type is fixed-width ``uint64`` rather than a pointer, so
it is not truncated on 32-bit builds.

These helpers are intentionally not installed in the hook table, and the
extension version remains zero. They reserve identity only; they do not
allocate a graphics buffer, configure or hide a sprite, or establish
hardware retirement. Active/retiring/pinned tokens cannot be released by
this path. The next required work is the per-pipe buffer ownership/reference
model and hardware-backed configure/hide/retire path.

Per-pipe buffer reference binding (2026-12-03)
----------------------------------------------

The shared pipe record now has a BUFFER_BOUND state. Internal bind/unbind
helpers associate a validated Haswell overlay allocation with exactly one
reserved pipe token. Binding verifies the overlay object identity, aperture
range, offset, DMA address, allocation size, and stride while holding
``accelerant_lock``. A reservation cannot be released while it has a buffer
reference; unbinding is permitted only in BUFFER_BOUND, before any configure
operation can arm SPR_SURF.

Haswell overlay-buffer release now scans all three shared pipe records under
the same lock and returns ``B_BUSY`` while any record references the buffer.
This is a derived reference count (one reference per matching pipe record),
avoiding a separately maintained counter that could drift on partial failure.
The existing legacy single-sprite owner is still retired through its verified
live-surface/vblank path before its allocation is freed.

The binding helpers are internal and are not exposed through the extension
hook table. No pipe-qualified configure/hide path exists yet, so BUFFER_BOUND
is the only new reference state currently reachable. The extension version
remains NONE. Next work is per-pipe hardware configure/hide and retirement,
including transition to ACTIVE/RETIRING/PINNED, followed by concurrent-pipe
and shared-buffer lifecycle tests.

Buffer lifetime serialization follow-up
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Haswell overlay-buffer object validation is now performed after acquiring
``accelerant_lock`` in both pipe binding and buffer release. This keeps the
object metadata check, pipe-reference publication/check, and allocator free
serialized against competing operations in other accelerant clones.

Pipe-qualified sprite retirement (2026-12-03)
---------------------------------------------

An internal token-qualified retirement operation now handles one A/B/C
record independently. It validates the token and retained allocation under
``accelerant_lock``, confirms the display power well and selected pipe route,
and checks that both staged ``SPR_SURF`` and live ``SPR_SURFLIVE`` are either
zero or identify that record's allocation before modifying registers.

The operation clears only the selected pipe's key/control/surface registers,
waits for that pipe's retrace, and requires the control enable bit, staged
surface, and live surface all to read back disabled/zero before dropping
that pipe's buffer reference. A mismatch, timeout, invalid aperture range,
or failed readback pins the record and preserves the reference. Retiring one
pipe does not clear another pipe's record even when both share the same
allocation.

The hide entry point is implemented internally but is not installed in the
extension hook table. There is not yet a per-pipe configure operation that
can safely create ACTIVE records, nor is the extension version enabled.

Pipe-disabled overlay retirement proof - 2026-12-03
--------------------------------------------------

The pipe-qualified retirement path now distinguishes a live routed pipe from
one already disabled by modeset or teardown. A live pipe still requires the
normal verified route and selected-pipe vblank sequence. A disabled pipe is
never written and is never used for a vblank wait; its record can return to
buffer-free ALLOCATED state only when readback proves all three conditions:

* the sprite enable bit is clear;
* the staged ``SPR_SURF`` address is zero; and
* the read-only live surface address is zero.

If any condition fails, or the pipe object cannot be identified uniquely, the
record remains pinned and its buffer reference is retained. This is a
conservative post-disable quiescence path, not evidence that the full
modeset/teardown ordering has been validated. Hardware readback semantics and
the complete mode-change race still require testing on 8086:0412.

Pipe-qualified sprite activation - 2026-12-03
---------------------------------------------

An internal configure entry point now activates a caller-selected A/B/C
sprite plane from a token that has already been bound to an overlay allocation.
The operation is serialized by ``accelerant_lock`` and performs the following
checks before arming the plane:

* confirms the Haswell display power well and the selected pipe's connected
  route;
* validates the exact token, ``BUFFER_BOUND`` state, overlay object identity,
  aperture address, DMA address, allocation size, and stride;
* reads the selected pipe's ``PIPE_SRC`` register for its own active source
  width and height, rather than using the legacy global ``current_mode``;
* validates the requested geometry, format, allocation layout, and complete
  sprite register image before any plane write;
* refuses to replace a non-disabled or nonzero staged/live plane that is not
  owned by this transaction;
* transitions to ``PROGRAMMING``, writes only the selected pipe's sprite
  registers with ``SPR_SURF`` last, drains stale retrace notifications, waits
  for that pipe's vblank, and requires staged control/surface and live surface
  readback before publishing ``ACTIVE``.

Any failure after the first plane write pins the record and retains its buffer
reference. Reconfiguration is deliberately not implicit: clients must hide
and retire the active token before binding/configuring another allocation.
The configure entry point is internal only; the extension version and public
hook table remain disabled pending ABI review and hardware validation.

The Haswell Volume 2c PRM trace confirms the PIPE_SRCSZ A/B/C register
addresses (6001Ch/6101Ch/6201Ch), its double-buffered update point, and its
13-bit horizontal [28:16] and 12-bit vertical [11:0] minus-one fields; reserved
bits [31:29] and [15:12] are checked as zero. The implementation conservatively
rejects source dimensions above 4096 until it can prove the applicable FBC and
panel-fitter restrictions are satisfied. PIPE_SRCSZ is double-buffered, so
runtime validation must still establish that a concurrent modeset cannot
leave the readback representing a pending rather than active configuration.

Outstanding validation includes compiling the latest commits and exercising
simultaneous independent A/B/C planes, per-pipe timing differences, latch
timeouts, foreign-plane conflicts, mode changes, suspend, and teardown on
physical 8086:0412 hardware. The extension remains internal and disabled in
the public hook table. This implementation is not a declaration of full PRM
compliance.

Per-pipe overlay modeset exclusion - 2026-12-03
------------------------------------------------

The modeset entry point now checks the independent A/B/C extension records
under ``accelerant_lock`` before it retires the legacy cursor/sprite or changes
DPMS, pipe routing, or framebuffer state. A record in FREE, ALLOCATED, or
BUFFER_BOUND is safe to carry across a modeset because BUFFER_BOUND has never
been written to ``SPR_SURF``. PROGRAMMING, ACTIVE, RETIRING, PINNED, and unknown
states fail the modeset with ``B_BUSY``. The owner must hide/retire the plane
and prove staged/live surface quiescence before retrying.

This is intentionally a gate, not automatic retirement: the public extension
remains disabled, and the current modeset routine holds ``accelerant_lock``.
Calling the lock-taking per-pipe retirement entry point from that critical
section would introduce recursive-lock ambiguity. The gate prevents the
modeset from disabling a pipe underneath an extension-owned fetch while
preserving the allocation reference on every uncertain path.

The modeset gate covers ``intel_set_display_mode``. DPMS-off now applies
the same sprite-ownership guard, and the DPMS path releases only the driver's
global display-well request after all known pipes are confirmed disabled.
System suspend/resume, accelerant clone teardown, and full kernel device
teardown still need a unified lifecycle protocol and physical hardware
validation. No claim of complete system power-management coverage is made.

DPMS-off exclusion for pipe-qualified sprites - 2026-12-03
----------------------------------------------------------

The Haswell DPMS-off path now applies the same per-pipe lifecycle guard before
retiring the legacy cursor or changing display power. Any PROGRAMMING, ACTIVE,
RETIRING, PINNED, or unknown extension record causes ``B_BUSY``; FREE,
ALLOCATED, and never-programmed BUFFER_BOUND records are permitted. DPMS-on is
not blocked because it does not intentionally stop the display fetch path.

This closes the direct DPMS-off path in addition to ``intel_set_display_mode``.
System suspend/resume, clone teardown, kernel device teardown, and explicit
power-well ownership still require separate audit and hardware validation.
Kernel teardown pin for outstanding sprite ownership - 2026-12-03
-----------------------------------------------------------------

After interrupt handlers and vblank semaphores are shut down, Haswell kernel
device teardown now checks the legacy sprite allocation tuple and all three
pipe-qualified records. Any legacy sprite buffer, non-free/non-reservation
record, buffer reference, pending surface, or retired-surface marker causes
the driver to pin the GGTT aperture plus register/shared areas and stop normal
unmapping. This deliberately leaks/pins resources rather than allowing a
possibly active sprite fetch to reference recycled or unmapped storage.

The kernel teardown path does not attempt sprite register writes or a vblank
wait: the display pipe may already be stopping, interrupts are being removed,
and the accelerant owns the route/latch protocol. Clean teardown therefore
still requires clients to hide and retire all sprites before device removal.
This is a last-resort safety net, not successful teardown; a pin requires
reset or power-cycle before those resources can be reclaimed.
Haswell global display power-well DPMS ownership - 2026-12-03
-------------------------------------------------------------

The accelerant now reacquires the driver-owned global display power-well
request before DPMS-on register access. After DPMS-off/standby/suspend has
disabled the pipes and completed port/panel programming, it may clear only
its own request bit. Release is refused unless every known pipe reports
disabled and the legacy plus pipe-qualified sprite state proves there is no
possible active fetch. BUFFER_BOUND is permitted because it has never been
programmed to a sprite surface register; its allocation reference remains
valid and configure must reacquire the well before programming.

The code deliberately does not wait for the well state bit to become zero:
BIOS, KVMR, or DEBUG may independently hold the well on. It verifies that
the driver's request bit cleared and leaves the state bit to reflect all
requesters. If pipe quiescence or readback is uncertain, the request remains
asserted and DPMS reports failure rather than risking register access while
the display domain powers down.

This is DPMS power-well ownership, not complete system/runtime PM. The
current device_hooks table exposes no suspend/resume callbacks, and no
Haswell-specific system suspend/resume state save/restore path has been
implemented. GT RC6/RPS remains disabled for Haswell in this driver; the
existing generic downclock routine is limited to SNB/IVB and must not be
enabled for Haswell without a separate PRM-reviewed sequence and hardware
validation.
Haswell GT power-policy fail-closed guard - 2026-12-03
------------------------------------------------------

The kernel power initialization path explicitly declines to apply the legacy
i965 clock-gating fallback on Haswell. The generic downclock helper also
explicitly returns ``B_NOT_ALLOWED`` for Haswell before any RC6/RPS register
writes. This preserves firmware-programmed GT power policy rather than
reusing a Sandy/Ivy Bridge sequence with incomplete Haswell PCODE mailbox
completion and interrupt handling. Haswell RC6/RPS is therefore not enabled
by this driver; implementing it requires a Gen7.5 PRM-derived sequence,
bounded PCODE ready/completion polling, GT idle/ring checks, interrupt
serialization, and hardware residency/latency validation.

Haswell system power-management boundary - 2026-12-03
-----------------------------------------------------

The kernel driver's current gDeviceHooks table contains the standard
open/close/free/ioctl/read/write hooks and NULL entries for the remaining
optional hooks. It has no suspend, resume, runtime-idle, or power-domain
callback. The accelerant's DPMS callback is a display policy operation invoked
by clients; it is not a system sleep notification and cannot guarantee that
the BCS engine, GGTT mappings, PCI state, or kernel-owned resources survive a
system suspend.

Consequently, this driver cannot safely claim system suspend/resume merely by
adding more work to intel_set_dpms_mode(). A real implementation needs a
kernel-level Haiku power-event contract that reaches the owning device while
the device and its synchronization primitives are still valid. Until that
contract exists, system sleep/wake must be treated as unsupported for this
driver's Haswell-specific state and must not be simulated with an invented
device hook or a userspace-only callback.

Required OS/driver integration sequence:

1. Add or use an explicit kernel power-notification API with defined ordering
   relative to PCI bus power transitions, interrupt masking, and device
   removal. The notification must execute in a context that permits the
   driver's required locks and bounded waits.
2. On suspend, prevent new BCS submissions and modesets; snapshot the final
   BCS completion sequence; wait for that exact sequence with a bounded
   timeout; stop the BCS ring only after completion is proven. On timeout,
   retain/pin the ring, completion page, framebuffer, and GGTT mappings.
3. Retire cursor and sprite fetches using their existing per-pipe ownership
   rules. Disable display pipes and release only the driver's display
   power-well request after readback proves all fetches quiescent. Save only
   state that the driver owns and can restore safely.
4. On resume, verify PCI device/BAR availability before MMIO; reacquire and
   confirm the display power well; restore GGTT/aperture and BCS ring state;
   reinitialize the completion page and sequence bookkeeping without allowing
   stale pre-suspend completions to satisfy new submissions; then restore
   display clocks, routes, pipes, primary plane, cursor, and any permitted
   sprite state in documented order.
5. Re-enable submissions and release retained resources only after ring,
   fence, display, and interrupt state have passed readback checks.

Acceptance requires repeated real system sleep/wake cycles on 8086:0412,
including BCS traffic immediately before suspend, forced fence timeout,
active cursor/sprite ownership, display-off/on, and failure injection at each
restore stage. A failed or ambiguous transition must leave submissions blocked
and retain potentially fetched memory until reset or power-cycle.

Current status: Haswell DPMS power-well request ownership and fail-closed GT
power policy are implemented in source. Kernel system suspend/resume,
runtime power management, GT RC6/RPS, and GPU hang recovery remain
unimplemented. No build, test, or physical sleep/wake validation is claimed
by this audit update.

Haiku legacy driver power-hook API verification - 2026-12-03
-------------------------------------------------------------

The power-event integration prerequisite was checked against Haiku's public
``headers/os/drivers/Drivers.h`` definition of ``device_hooks`` and the
``B_CUR_DRIVER_API_VERSION`` declaration. The legacy hook structure contains
open, close, free, control, read, write, select, deselect, readv, and writev
callbacks. It defines no suspend, resume, runtime-idle, or device-power-state
callback. The intel_extreme driver's ``gDeviceHooks`` initializes its optional
select/vector entries to NULL and has no private power-event registration.

This confirms a boundary in the legacy driver interface, not proof that no
other kernel subsystem could ever provide a power notification. Before driver
implementation, the Haiku kernel/PCI/ACPI owners must identify an existing
system-wide notification with guaranteed callback ordering and lifetime, or
introduce a documented API. The driver must not repurpose ``device_control``
for an unsolicited callback, poll ACPI state from the accelerant, or infer
system suspend from a DPMS request: none provides a reliable ordering point
against PCI power loss, interrupt shutdown, or device removal.

Implementation decision: no speculative suspend/resume callback was added to
``device_hooks`` and no userspace-only workaround was added. The next code
change belongs at the OS power-event boundary; once its contract is established,
the Haswell driver can register and implement the bounded BCS/display quiesce
and restore protocol documented above. This is an intentional safety stop,
not a claim that system power management is complete.

BCS completion trust boundary - 2026-12-03
------------------------------------------

The latest source review distinguishes crash-safe lifetime tracking from a
kernel-enforced submission boundary. The current accelerant writes BCS
commands directly into the shared GGTT ring and publishes a monotonically
increasing sequence through ``INTEL_PUBLISH_BCS_SEQUENCE`` before writing the
ring tail. The kernel validates the ring/fence/framebuffer allocation ranges
and stamps registered allocations with that sequence. This protects against
ordinary client exit and uncertain completion by retaining allocations.

It does not yet make the sequence a security boundary against a compromised
or deliberately misbehaving accelerant. The publication ioctl receives the
sequence number, not a kernel-owned immutable command batch. The kernel does
not parse and authenticate the actual MI_FLUSH_DW packets, does not own a
shadow copy of the submitted ring contents, and cannot prevent a process with
write access to the shared ring from changing commands after publication.
Consequently, the kernel cannot prove from the ioctl payload alone that the
published sequence will be written by the GPU after all referenced BLTs.
The allocation stamping protocol is therefore a cooperative-client crash
safety mechanism, not a hostile-client-safe GPU fence capability.

The current audit's phrase "forged forward publication can only fail closed
by waiting for a fence that hardware never writes" is too strong: an ioctl
caller can publish the next numeric sequence without proving that the
corresponding completion packet is present and immutable. This must not be
treated as a verified kernel guarantee.

Required architectural closure:

* Move BCS submission to a kernel-mediated interface that copies a bounded
  command batch into kernel-owned or otherwise immutable storage, validates
  every packet/opcode/length/address/pitch/coordinate and all referenced
  allocation ranges, and appends the completion packet itself.
* Publish the sequence and stamp allocation lifetimes as one kernel
  transaction over that validated immutable batch.
* Ensure hardware consumes only the validated storage. A userspace-writable
  ring cannot be made safe by validating it once and then allowing mutation
  before the GPU fetches it.
* Keep the completion record outside user-writable mappings, or otherwise
  ensure only the GPU can advance it and userspace cannot forge completion.
* Retain the existing fail-closed timeout/quarantine behavior for any
  submission, completion, reset, or teardown ambiguity.

Until this is implemented, the BCS completion fence is genuine for the
cooperative in-tree accelerant's normal execution path, but its kernel
validation and shared-memory lifetime guarantee is not robust against a
malicious or corrupted userspace writer. No full security or command-stream
compliance claim is made.

Linux i915 Haswell feature-gap closure plan - 2026-12-04
========================================================

This section scopes the remaining work against the Haswell/Gen7.5 feature
set in Linux i915. It is not a promise of modern i915 parity: features
introduced for later GPU generations, such as GuC submission and newer
graphics-engine capabilities, are not Haswell requirements.

P0 - Kernel-owned BCS submission and GPU memory safety
------------------------------------------------------

* Replace userspace writes to the hardware BCS ring with a kernel-mediated
  bounded-batch submission interface.
* Copy command batches into kernel-owned storage, validate packet lengths,
  opcodes, flags, address spaces, pitches, coordinates, and allocation bounds,
  append completion records in the kernel, and ensure hardware fetches only
  immutable validated commands.
* Move completion authority out of user-writable memory. Associate each
  submitted batch with the exact allocations it references rather than
  relying indefinitely on whole-registry conservative stamping.
* Build a real buffer-object layer: allocation handles, references, pinning,
  residency, eviction policy, CPU/GPU cache-domain transitions, and deferred
  destruction after GPU completion.
* Add per-process ownership and authorization. Validate ioctl structures,
  object handles, mappings, and lifetime transitions independently of the
  accelerant's cooperation.
* Add BCS hang detection, bounded reset/reinitialization, error capture, and
  quarantine when reset cannot prove that memory fetches have stopped.

P1 - 2D acceleration and synchronization
----------------------------------------

* Complete BCS operations with a tested format/ROP matrix, overlap-safe copy
  semantics, clipping, pitch constraints, and explicit unsupported-operation
  fallbacks.
* Implement cache-coherency transitions for CPU writes, BCS reads/writes,
  scanout, and cursor/sprite consumers using Haswell-specific rules.
* Add independent tests for packet construction, command validation, fence
  ordering, ring wrap, timeout, client termination, reset, and concurrent
  allocation retirement.
* Expose accurate engine capabilities only when each advertised operation
  has a validated implementation and fallback.

P1 - Display pipeline
---------------------

* Complete Haswell DDI port buffer programming and sequencing, transcoder
  routing, pipe/port clock selection, and WRPLL allocation/programming.
* Implement DP AUX transactions and link training, including lane count,
  link rate, training patterns, retries, and failure rollback.
* Complete HDMI/DVI port setup, eDP panel power sequencing/backlight, and
  hotplug detection/notification.
* Complete pipe/transcoder/plane enable and disable ordering, watermark
  calculation and programming, framebuffer pinning, and atomic rollback.
* Add multi-display, MST where supported by the platform path, panel-fitter,
  low-power watermark, and suspend/resume transition tests.

P2 - Plane, cursor, and color management
----------------------------------------

* Complete per-pipe sprite formats and color conversion only where the
  Haswell PRM and Haiku API semantics can be matched exactly.
* Implement safe plane scaling, clipping, keying, gamma/CSC behavior, and
  shared watermark arbitration where supported; otherwise reject requests
  and use a documented software fallback.
* Complete hardware cursor format/position/visibility tests across pipes,
  modesets, DPMS, and teardown.
* Keep legacy overlay behavior explicitly separate from Gen7.5 sprite-plane
  capabilities; do not advertise unverified overlay extensions.

P2 - Power management and recovery
----------------------------------

* Establish a documented Haiku kernel/PCI/ACPI suspend-resume notification
  contract before adding driver callbacks.
* Implement Haswell GT RC6/RPS only after PRM review and safe forcewake and
  power-well ownership are available.
* Add runtime power management, per-domain display/GT power references,
  reset/recovery coordination, and repeated physical sleep/wake testing.

Cross-cutting acceptance gates
-------------------------------

* Build all affected kernel, accelerant, and test targets with warnings
  treated as failures where the tree supports that policy.
* Run deterministic unit tests, ioctl fault injection, allocation/ring
  lifetime tests, process-exit tests, and concurrency stress tests.
* Run real 8086:0412 hardware tests for every register sequence, supported
  pixel format, display route, BCS operation, timeout, reset, and power
  transition. Capture register state and verify visible output.
* Do not mark a feature complete based only on source presence or a successful
  compile. Keep unsupported capabilities unadvertised until their acceptance
  gates pass.

Implementation order: P0 kernel submission/memory safety; P1 BCS correctness
and recovery; P1 complete DDI/modesetting; P2 planes/cursor/color; P2 power
management. This order addresses the shared-memory trust boundary before
adding more GPU features that would depend on it.

Intel HD Graphics 4600 target restriction
------------------------------------------

This workstream targets PCI vendor/device ``8086:0412`` only: Haswell GT2
desktop integrated graphics, marketed as Intel HD Graphics 4600. Hardware
register programming and feature claims must be checked against the Haswell
Gen7.5 PRM and the exact 0412 platform configuration.

Do not generalize new implementation to other Haswell IDs (including mobile
GT1/GT2/GT3 and Crystalwell), Ivy Bridge, Broadwell, later Intel generations,
or generic i915 abstractions. Existing shared driver code may continue to
serve other chipsets, but changes in this workstream must be gated or
structured so they do not silently alter those devices' behavior.

Only Haswell/HD 4600 hardware capabilities are in scope: its render and
blitter command streamers, GGTT address model, Gen7.5 display pipes and DDI
ports, Haswell sprite/cursor planes, Haswell watermark and power-well rules,
and the corresponding supported display interfaces. Do not add GuC, CCS,
modern PPGTT assumptions, or later-generation engine/display features.

Any feature borrowed conceptually from Linux i915 must be translated to the
Haswell 0412 register model and Haiku kernel interfaces; the Linux feature
name alone is not evidence that the 0412 hardware supports it.

HD 4600-only BCS sequence qualification
----------------------------------------

The kernel now has an explicit ``intel_is_hd4600()`` predicate requiring
PCI vendor/device ``8086:0412``. The BCS sequence-publication ioctl rejects
all other IDs, and the allocation-retirement wait path applies this sequence
protocol only to that exact device. This prevents the new sequence accounting
from being silently generalized to other Haswell GT1/GT2/GT3/Crystalwell
variants. It does not implement kernel-owned immutable command submission;
the cooperative-client trust limitation above remains.

HD 4600 kernel-owned BCS submission: implementation gate
--------------------------------------------------------

A source audit of the current 0412 path confirms that the accelerant's
``QueueCommands`` writes command DWORDs directly through
``shared_info->blitter_ring_buffer.base`` and then publishes a sequence using
``INTEL_PUBLISH_BCS_SEQUENCE`` before writing the hardware tail. The kernel
publication request contains only ``magic`` and ``sequence``; it does not
contain a batch pointer/length, a kernel-copied command stream, or an explicit
allocation-reference list.

The BCS ring descriptor and completion-page offset are in
``intel_shared_info``. The shared-info area is cloned into the accelerant with
read/write permissions. Consequently, validating the current ring in place
would not close a time-of-check/time-of-use race: userspace can change command
DWORDs after validation and before BCS fetches them. Sequence monotonicity and
the existing conservative allocation stamping do not authenticate the
commands or make their bytes immutable.

The following is the required 0412-only migration. Do not enable a partially
migrated path:

1. Add a versioned, fixed-width BCS submit ioctl ABI with a bounded user batch
   pointer and byte length. Validate the complete request size, version,
   alignment, maximum length, and user-copy result before taking hardware
   action.
2. Allocate and retain the hardware-consumed BCS ring exclusively in kernel
   state. Do not expose its CPU mapping or writable descriptor to the
   accelerant. The kernel must own ring head/tail accounting and all MMIO tail
   writes. Remove the BCS ring base from the writable shared-info contract.
3. Copy the submitted batch into kernel-owned staging memory. Validate the
   copied DWORD stream, not the original userspace memory. Reject unknown
   opcodes, truncated packets, unsupported command forms, unaligned packet
   boundaries, invalid length fields, and unapproved register/immediate
   writes.
4. For each supported Gen7.5 BLT packet, validate every address against a
   registered allocation and its exact extent, including pitch, tiling mode,
   bytes-per-pixel, row/column bounds, overlap semantics, and arithmetic
   overflow. The parser must validate all source and destination accesses.
5. Append the MI_FLUSH_DW completion stores in kernel memory. The sequence
   value and destination addresses must be generated by the kernel and must
   not be user-controlled. The completion record must not be writable through
   the accelerant's mapping.
6. Under one submission/lifetime critical section, reserve ring space, copy
   the validated immutable batch and kernel fence packet into the ring, stamp
   exactly the referenced allocations, publish the sequence, and then write
   the hardware tail. Any failure before tail publication must leave the
   GPU-visible tail unchanged.
7. Retire only the allocations referenced by that submission after the
   kernel-owned completion record reaches the corresponding sequence. A
   timeout or untrusted completion state must quarantine affected allocations
   and prevent ring reuse until reset establishes quiescence.
8. Add negative tests for malformed packets, user-buffer mutation during
   submission, stale/future sequences, allocation free races, ring wrap,
   fence wrap, copy faults, and concurrent submissions. Hardware tests on
   PCI ID ``8086:0412`` must confirm packet execution and post-sync ordering.

Until all stages are implemented, built, and exercised on 8086:0412 hardware,
the existing BCS path remains a cooperative accelerant protocol. It must not
be described as kernel-authenticated, immutable, or hostile-client-safe.

Mapping and copy primitives confirmed during implementation review
------------------------------------------------------------------

The kernel driver uses Haiku's ``user_memcpy`` in its existing ioctl path,
so a future bounded submit ioctl can copy a caller batch into kernel memory
with a checked copy result. The existing GART allocator exposes
``allocate_memory``/``free_memory`` and records GGTT allocations, but those
operations alone do not establish a protected CPU mapping for a ring.

The current initialization stores ``info.aperture_base`` in the shared
``intel_shared_info.graphics_memory`` field. ``init_common`` clones the
shared-info area read/write, and the accelerant directly accesses
``graphics_memory`` for aperture-backed objects. Therefore it is not enough
to allocate a second GGTT ring and merely omit its descriptor: the aperture
mapping and pointer exposure must also be examined and constrained so that
the accelerant cannot write the hardware-consumed ring by deriving its GGTT
offset. A kernel staging copy followed by a copy into a still user-writable
ring would retain the same race.

Required design constraint: separate the CPU-visible user aperture mapping
from the kernel-owned BCS command storage, or introduce a mapping/protection
mechanism that makes the BCS ring inaccessible to user writes while retaining
the required display/framebuffer mappings. The kernel must retain a valid
kernel virtual mapping for command writes and the GPU must fetch only from
that protected storage. Confirm the GART mapping API's aliasing and protection
semantics before changing allocation flags or mapping lifetimes.

``user_memcpy`` is the established user-copy primitive in this driver. No
new submission ioctl or parser should be wired into hardware until the
protected ring mapping and kernel-owned ring head/tail/MMIO ownership are
implemented together. This avoids mistaking a checked copy or packet parser
for a closed GPU command-stream trust boundary.

GART aperture mapping audit (HD 4600 BCS blocker)
-------------------------------------------------

The GART implementation has now been traced through the Intel backend and
the generic AGP/GART manager:

* ``headers/private/graphics/AGP.h`` exposes ``map_aperture`` returning an
  ``aperture_id`` and an aperture base address. ``get_aperture_info`` returns
  base, physical base, size, and reserved size. Neither operation returns an
  area ID or a per-range CPU protection handle.
* The Intel backend's ``intel_map()`` maps the physical graphics aperture
  with ``map_physical_memory()`` using ``B_READ_AREA | B_WRITE_AREA``. The
  mapping is retained internally by the backend; its public GART interface
  does not expose that area's ID for selective cloning or protection.
* The generic manager's ``Aperture::AllocateMemory()`` allocates wired
  physical pages (outside its test configuration), and ``BindMemory()``
  binds those pages into the GTT. ``allocate_memory()`` returns the GGTT
  aperture address, not a user mapping or an independently protectable area.
* The driver obtains the aperture base through ``map_aperture`` and writes
  that address into ``intel_shared_info.graphics_memory``. The accelerant
  uses ``graphics_memory`` as the CPU base for aperture-backed objects.
* The generic GART API has no operation to revoke CPU write access to one
  GGTT allocation, create a read-only user alias, or keep a kernel-only
  allocation mapping while exposing the rest of the aperture.

This confirms an API-level limitation: changing ``B_APERTURE_NON_RESERVED``
or ``B_APERTURE_NEED_PHYSICAL`` cannot by itself make a BCS ring kernel-only.
Those flags govern aperture allocation behavior/physical backing; they are
not per-allocation CPU mapping protections. Likewise, hiding the ring
descriptor from ``intel_shared_info`` is insufficient while a writable
aperture alias may still be reachable.

The exact user-team mapping and alias semantics of the physical aperture
area still require verification against Haiku VM area cloning/mapping rules;
the pointer in shared-info alone is not proof of a user mapping. Do not claim
that the accelerant can write every aperture byte until that VM behavior is
confirmed. Conversely, do not claim the ring is protected: the present GART
contract supplies no selective protection primitive.

Safe implementation choices now require one of the following, verified
against the VM/GART implementation before coding:

1. Extend the GART contract with a kernel-only aperture allocation/mapping
   facility, including explicit kernel mapping lifetime and no user-writable
   alias for the protected range; or
2. Provide a separate user aperture mapping that excludes protected GGTT
   ranges, with the kernel retaining the complete aperture mapping; or
3. Establish a different kernel-owned GPU-fetchable ring storage model whose
   GGTT mapping cannot be reached through the accelerant's writable CPU view.

Any GART API change must preserve existing allocation/bind semantics for
other graphics drivers. The Intel HD 4600 driver must opt into the new
facility explicitly, and the implementation must not silently change the
mapping behavior of other devices. Until the VM alias question and one of
these isolation designs are resolved, kernel-owned immutable BCS submission
remains blocked and the cooperative sequence/lifetime protocol remains the
only implemented path.


Kernel/user virtual-address-space distinction (HD 4600 mapping audit)
---------------------------------------------------------------------

The source trace narrows, but does not yet completely resolve, the previous open question:

* The Intel GART backend calls AreaKeeper::Map() for the physical aperture
  with B_ANY_KERNEL_BLOCK_ADDRESS. AreaKeeper::Map() is a thin wrapper around
  map_physical_memory(). The flag and the B_READ_AREA/B_WRITE_AREA protection
  arguments alone do not establish which team owns the resulting mapping or
  whether another team can dereference it; that must be resolved from the
  map_physical_memory() implementation and area ownership rules.
* The backend retains the aperture area's ID privately in its
  intel_info.aperture_area. The GART public API returns an aperture_id and
  aperture metadata, not the physical mapping area's ID. The generic manager
  does not expose an operation to clone that kernel mapping into a team or
  to create a range-limited user alias.
* The Intel graphics driver publishes the kernel aperture virtual address as
  shared_info.graphics_memory. init_common() clones the shared information
  area and the MMIO registers area, but does not clone an aperture area. The
  raw pointer in shared-info therefore does not itself create a valid user
  mapping.
* The accelerant nevertheless uses graphics_memory as a CPU base for
  aperture-backed objects and derives CPU pointers from it. This path needs
  an explicit, valid user mapping; pointer arithmetic on the kernel virtual
  address is not sufficient. The mapping contract is currently implicit and
  must be resolved before redesigning the BCS ring.

This means the earlier concern should be stated precisely: source code proves
that the Intel backend retains the physical-aperture mapping area ID privately
and that the accelerant is not given that ID to clone. It does not yet prove
whether the mapping is owned by the kernel team, whether a separate user alias
exists, or whether the accelerant's direct CPU accesses are valid. The next
investigation must trace map_physical_memory() and area ownership, then locate
any alias and determine its range and protections.

Do not treat shared_info.graphics_memory as a user mapping capability.
Before implementing kernel-owned BCS submission, either establish the existing
user mapping and isolate the BCS range from it, or add an explicit mapping API
that creates a user-visible aperture view excluding protected ring/fence
ranges while retaining the kernel mapping. Any new API must be opt-in for
PCI ID 8086:0412 and preserve existing behavior for other devices.


VM mapping ownership result: physical aperture alias (HD 4600)
---------------------------------------------------------------

The kernel VM implementation resolves the ownership question for the mapping
created by the Intel GART backend:

* ``__map_physical_memory_haiku()`` calls ``vm_map_physical_memory()`` with
  ``VMAddressSpace::KernelID()``. The Intel backend's physical aperture map is
  therefore created in the kernel address space, not the accelerant team's
  user address space.
* The user ``_user_clone_area()`` path calls ``vm_clone_area()`` with
  ``kernel == false``. ``vm_clone_area()`` rejects a source area carrying
  ``B_KERNEL_AREA`` when the caller is not the kernel, returning
  ``B_NOT_ALLOWED``. The kernel aperture mapping cannot simply be cloned by
  the accelerant.
* The accelerant's ``init_common()`` clones the shared-info and MMIO areas;
  it does not obtain a user aperture area. Nevertheless, several accelerant
  paths form CPU pointers by adding GGTT offsets to
  ``shared_info.graphics_memory``. That field currently contains the kernel
  virtual aperture address. No separate user alias has been found in the
  traced initialization path.

This is no longer merely a hypothetical alias concern. The source path shows
that the published pointer is not made user-accessible by cloning shared-info,
and the normal user clone path cannot clone the kernel aperture area. The
existing accelerant CPU access path therefore lacks a demonstrated valid
user mapping and must be treated as a correctness defect until a supported
mapping is supplied and tested. Do not solve it by weakening kernel-area
protections or exposing the entire kernel mapping.

Required HD 4600 correction before immutable BCS submission:

1. Add a separate user-team aperture mapping with an explicit area ID and
   bounded mapping lifetime. Its CPU permissions and address-space ownership
   must be intentional and validated by the kernel VM APIs.
2. Keep the kernel aperture mapping private. Reserve a GGTT interval for the
   BCS ring and completion records that is absent from every user mapping,
   not merely hidden from shared-info descriptors.
3. Provide distinct kernel and user CPU bases in private driver/accelerant
   state. Never publish a kernel virtual address as an accelerant pointer.
4. Update all aperture-backed CPU access sites, including framebuffer,
   cursor, overlay, and ring users, to use the correct mapping base and
   checked offsets. Preserve the existing GGTT GPU addresses.
5. Add mapping creation/clone failure unwind, process-exit cleanup, device
   teardown pinning, range/protection tests, and a negative test proving that
   an accelerant cannot read or write the protected BCS ring/fence pages.
6. Only after that mapping contract is implemented should the kernel-owned
   submit ioctl, immutable batch parser, kernel-generated fence, exact
   allocation references, and kernel-owned ring tail path be wired in.

This VM finding blocks a claim of full conformance: the current accelerant's
aperture CPU pointer contract is not proven valid, and kernel-owned BCS
submission cannot safely be layered on top of it. It also warrants a separate
regression review of existing framebuffer/cursor/overlay CPU mappings before
further acceleration features are enabled.


HD 4600 mapping design refinement: per-allocation user views
-----------------------------------------------------------

The VM implementation provides a viable primitive, but not a driver-facing
API: ``vm_map_physical_memory(team, name, address, addressSpec, size,
protection, physicalAddress, alreadyWired)`` creates a device-cache mapping
in the specified address space. The kernel's ``__map_physical_memory_haiku``
wrapper currently hardcodes ``VMAddressSpace::KernelID()``. The ordinary
user ``_user_clone_area`` syscall cannot clone the GART aperture's kernel
area, and no user syscall for mapping arbitrary physical memory was found in
this VM path.

Prefer per-allocation mappings over mapping the aperture minus a protected
hole. The kernel should expose a narrow, driver-mediated mapping operation
that accepts an allocation identity, not an arbitrary physical address or
GGTT offset. It must:

* Resolve the allocation in the kernel allocation registry and reject ring,
  completion, status, and any other kernel-owned allocations.
* Verify the allocation belongs to the requesting device and caller/team,
  and that the requested subrange is wholly inside the allocation with
  overflow-safe arithmetic and page-granularity constraints.
* Derive the physical aperture address from the trusted aperture physical
  base plus the registered GGTT offset; never trust a user-supplied physical
  address.
* Create a user-team device mapping with the intended CPU protection and
  architecture-appropriate memory type. The mapping must not grant kernel
  permissions, and cache/WC semantics must match the GART aperture contract.
* Return an area ID and user virtual base; track both against the owning
  team and allocation. Revoke mappings before freeing/rebinding allocations,
  on team death, and during device teardown. If revocation or GPU-idle state
  is uncertain, pin the allocation and aperture rather than reuse it.
* Keep the existing kernel aperture mapping private. Accelerant CPU accesses
  must use the returned user mapping; GPU command addresses remain GGTT
  offsets/addresses and are not replaced by CPU virtual addresses.

The VM primitive's presence does not establish that it is safe to call from
an external driver module or that its device-cache memory-type behavior is
correct for this PCI BAR on all supported architectures. Before implementation,
verify symbol export/link availability, check_protection() handling of the
requested user permissions, exact memory-type selection, partial-page and
mapping-size semantics, and cleanup behavior. Add a focused kernel VM API if
needed rather than calling a non-exported internal symbol or weakening
``B_KERNEL_AREA`` protections.

Required implementation sequence: (1) add the narrow VM/kernel mapping API
and tests; (2) add per-team allocation mapping records and revocation; (3)
replace every accelerant CPU dereference of ``graphics_memory + offset`` with
an allocation mapping; (4) reserve BCS ring and completion allocations as
kernel-only; (5) implement immutable BCS submit and fence publication; (6)
run multi-team, process-exit, mapping-revoke, allocation-free, and physical
HD 4600 tests. This supersedes any suggestion that simply mapping the whole
aperture into user space, or cloning the kernel aperture area, is acceptable.


HD 4600 owner-team exit notification investigation
-------------------------------------------------

Haiku has an internal team watcher mechanism:

* ``headers/private/kernel/team.h`` declares ``start_watching_team(team_id, hook, data)`` and ``stop_watching_team(team_id, hook, data)``.
* ``src/system/kernel/team.cpp`` registers a watcher against a live ``Team`` and invokes its callback from ``team_delete_team()`` before the team's address space is removed.
* Registration can fail with ``B_BAD_TEAM_ID`` if the team is already dying. Registration must be coordinated with allocation publication so an allocation is never left untracked.
* The callback is invoked while ``team_delete_team()`` still holds its ``TeamLocker``. It must not perform operations that can recursively acquire the team lock, wait on a blocking driver semaphore, or otherwise perform unbounded teardown work. A callback that simply takes the allocation lock and calls into VM teardown is not safe without a lock-order proof.
* The watcher declarations are in a private kernel header and are not present in ``headers/os/drivers/KernelExport.h``. The Intel driver must not include the private header and assume those symbols are linkable from a loadable driver. A driver-facing kernel export or narrow lifecycle service is needed.

The watcher callback timing is useful, but it does not by itself solve safe allocation reclamation. The callback's lock context and the team address-space teardown ordering must be reconciled with area deletion and mapping revocation. Do not add a callback that frees GART allocations or deletes user areas until that ordering is explicitly supported and tested.

Next kernel integration step:

1. Define a small driver-facing team-exit registration API with explicit callback context and documented callback lock constraints, or add a kernel-managed owner-resource object that performs revocation at a safe point.
2. Ensure registration and allocation publication are atomic with respect to team exit; unwind the GART allocation if registration fails.
3. At owner exit, revoke all allocation aliases before the team's address space disappears, then wait for or pin outstanding BCS references before returning the GGTT range to the allocator.
4. On explicit free, unregister or decrement the owner's watch state only after all mappings are revoked and the GPU retirement fence is complete.
5. Test races between allocation/watch registration, team exit, explicit free, BCS submit, and device teardown.

Until the kernel-facing lifecycle API and lock ordering are implemented, the existing HD 4600 policy remains fail-closed: user allocations surviving device teardown pin the aperture. This is intentional safety behavior, not a complete owner-exit cleanup implementation.
