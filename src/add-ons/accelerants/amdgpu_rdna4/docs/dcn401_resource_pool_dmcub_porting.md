# DCN 4.0.1 resource-pool and DMCUB porting notes

Audit date: 2026-12-31
Target: Navi 48 / RDNA4 / DCN 4.0.1
Reference implementation: Linux AMD Display Core (DC)

## Scope

This note converts the current upstream DCN401 implementation structure into
Haiku bring-up requirements. It is not a register-programming implementation.
The branch currently has no DCN401 resource pool or hardware sequencer, so
copying isolated register writes before the resource and firmware ownership
model exists would be unsafe.

Primary source files to track in Linux:
- `drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c`
- `drivers/gpu/drm/amd/display/dc/hwss/dcn401/dcn401_hwseq.c`
- `drivers/gpu/drm/amd/display/dc/dcn401/dcn401_init.c` and the DCN401
  block-specific headers/implementations under `dc/dcn401/`
- `drivers/gpu/drm/amd/display/amdgpu_dm/` for the OS-facing integration
- `linux-firmware/amdgpu/dcn_4_0_1_dmcub.bin` for the matching DMCUB image

## Resource-pool construction is the hardware inventory

Linux's DCN401 resource constructor is not just a table of register offsets.
It creates the generation-specific hardware objects and binds their function
tables, register maps, capabilities and resource counts into a coherent pool.
The implementation references DCN401 HUBBUB, MPC, HUBP, DPP, OPTC/timing
generator, DSC, DCCG, IRQ service, stream encoders, HPO/DP and FRL link
encoders, audio, clock sources and the DML2 wrapper.

Haiku must build the equivalent inventory from trusted IP Discovery data and
the actual fused hardware configuration. Do not assume every logical pipe,
encoder, PLL, AUX engine or DSC engine is present merely because a register
header defines an instance. Validate every discovered base-address segment,
instance count, and register index before exposing a block object.

Recommended Haiku ownership model:

1. A per-device immutable discovery snapshot owns IP versions, die/instance
   identities, base-address segments, and the board/BIOS connector topology.
2. A resource-pool object owns every instantiated block object and its
   capability record. Construction is all-or-nothing.
3. A DCN401 sequencer consumes only a complete pool; it does not discover
   hardware or guess register bases while programming a modeset.
4. A validated display state owns explicit pipe, encoder, clock, link and
   framebuffer allocations. A failed validation/programming operation rolls
   all allocations back before the state can be reused.
5. Teardown disables active streams and interrupts, releases firmware-owned
   resources through their protocol, destroys block objects, then releases
   discovery/TMR and PCI mappings.

The first pool should deliberately expose one conservative display pipeline.
Additional resources should be enabled only after their instance mapping and
rollback behavior are tested.

## DMCUB is a required ownership boundary

DCN401 bring-up must treat DMCUB/DMUB as an active hardware-management
component, not as an optional firmware blob. The Linux firmware tree carries
the DCN401 image as `amdgpu/dcn_4_0_1_dmcub.bin`; firmware availability,
version, signature policy and supported IP revision must be checked as
separate concerns. The current Haiku PSP firmware handoff is not a DMCUB
firmware provider and must not be reused as if it were one.

Required DMCUB stages:

1. Select the exact image using the discovered DCN/IP revision and a
   maintained firmware compatibility table.
2. Validate container bounds, header/version fields, payload size and
   authenticity according to an explicit trust policy.
3. Establish required clocks, power and reset prerequisites from verified
   DCN401 sequencing.
4. Load the image through the documented DCN401 firmware path; perform
   required cache/DMA synchronization.
5. Poll the documented ready/status handshake with a bounded timeout.
6. Initialize mailbox/ring command transport, sequence numbers, response
   validation, timeout handling and recovery.
7. Keep DMCUB-owned state synchronized across display power transitions,
   suspend/resume and teardown.

Do not issue undocumented mailbox commands or assume that a PSP boot success
means DMCUB is ready. PSP firmware startup and DMCUB startup are separate
firmware lifecycles.

## Critical PHY ownership hazard

Recent upstream DCN401 fixes explicitly remove direct RDPCS PHY-state reads
because DMCUB owns the PHY on DCN31+ and may gate its reference clock. Reading
RDPCS while REFCLK is gated can hang the register interface; firmware knows
the PHY clock state.

Haiku rules:
- Do not poll RDPCS PHY status as a generic readiness test.
- Do not read PHY state registers unless the DCN401/DMCUB contract guarantees
  the relevant reference clock is enabled.
- Route PHY power, lane setup and state queries through the supported
  DMCUB/DMUB or documented hardware-sequencer path.
- Keep a timeout around every firmware command and never wait indefinitely
  for PHY state.
- Treat a mailbox timeout as a failed transition; do not continue to stream
  enable with partially configured lanes.

This also means DP UHBR and HDMI FRL protocol state machines in the portable
layer are not evidence that the source PHY is operational. Those state
machines must be connected to the correct DMCUB/PHY operations before
advertising the corresponding link rates.

## DCN401 initialization and modeset transaction

Implement the first modeset as a strict transaction:

1. Read and validate boot display state before changing clocks or disabling
   anything. Preserve a working firmware/boot display until the replacement
   pipeline is ready.
2. Construct the resource pool and validate one output/pipe allocation.
3. Compute mode bandwidth, DCF/DISP/DPP clocks, watermarks, DET/ROB and
   memory-arbitration settings before programming.
4. Acquire the required clock, power and firmware locks in a fixed order.
5. Program DCCG and HUBBUB prerequisites, then HUBP/DPP/MPC/OPP and timing
   generator state, followed by encoder/PHY/link state.
6. Enable the stream only after link training and sink configuration succeed.
7. On any failure, disable in reverse order, release locks and restore the
   previous state. A failed allocation or programming attempt must not leave
   a phantom plane, pipe or clock reservation in the next validation.

The first output target remains single-display HDMI TMDS (not FRL), because it
reduces link-training variables while validating the scanout pipeline. DP
HBR fallback can follow once the same pipeline is stable. UHBR and FRL must
remain disabled until their source PHY, FEC and stream programming paths are
real.

## Required test plan before hardware enablement

- Resource-pool constructor: missing/duplicate/out-of-range IP instances,
  fused-off pipes, invalid register segments and every partial-allocation
  failure point.
- DMCUB: malformed image, wrong IP revision, signature rejection, DMA/cache
  sync failure, ready timeout, mailbox timeout, bad response sequence,
  reset and retry.
- PHY ownership: no RDPCS reads while reference clock is gated; firmware
  error/timeout prevents stream enable.
- DML2: pixel clock, bandwidth, watermark, DET, pipe split, ODM and DSC
  boundaries using reference vectors.
- Modeset: successful commit, every stage's injected failure, rollback,
  repeated mode changes, hot-unplug and suspend/resume.
- Hardware: full Haiku build and runtime on a named Navi48 board, with serial
  logs and captured link/clock/pipe state. Portable host tests alone cannot
  establish electrical correctness or physical scanout.

## Current branch boundary

The branch has AUX/EDID, DP/HDMI protocol helpers, PCI/BAR5 ownership,
IP-discovery/TMR readers, PSP staging/boot scaffolding and a CPU 2D renderer.
It does not yet have a DMCUB loader/transport, DCN401 resource pool, hardware
sequencer, source PHY operations or a scanout commit path. The kernel probe
module remains probe-only and does not instantiate `HaikuRdna4Device`.

No DMCUB firmware binary is bundled by this note. Firmware packaging and
licensing must be handled separately, and the driver must not silently fall
back to an unverified image.

## Upstream references

- Linux DCN401 resource pool:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c
- Linux DCN401 hardware sequencer:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/hwss/dcn401/dcn401_hwseq.c
- DCN401 DMCUB firmware:
  https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/amdgpu/dcn_4_0_1_dmcub.bin
- Upstream patch removing unsafe RDPCS PHY reads:
  https://mail-archive.com/amd-gfx%40lists.freedesktop.org/msg154296.html
