# Haswell BCS command-stream and completion-fence audit

Status: PRM-grounded design review. No Haswell BCS submission path is enabled by this
document. The current HD 4600 (8086:0412) 2D accelerant remains CPU-raster-only until
the full ring, completion, cache-coherency, and teardown work is implemented and tested.

## Primary Intel sources

- [Haswell Volume 10: Blitter (2013-12-18)](https://cdrdv2-public.intel.com/690983/intel-gfx-prm-osrc-hsw-blitter.pdf)
- [Haswell Volume 6: Command Stream Programming (2014-01-21)](https://cdrdv2-public.intel.com/690970/intel-gfx-prm-osrc-hsw-command-stream-programming_1.pdf)
- [Haswell Volume 2b: Command Reference - Instructions](https://cdrdv2-public.intel.com/690981/intel-gfx-prm-osrc-hsw-instructions.pdf)
- [Haswell Volume 2c: Command Reference - Registers](https://cdrdv2-public.intel.com/690982/intel-gfx-prm-osrc-hsw-registers.pdf)
- [Haswell Volume 5: Memory Views](https://cdrdv2-public.intel.com/690978/intel-gfx-prm-osrc-hsw-memory-views.pdf)

Intel's official Haswell PRM index lists these as separate volumes. Use the BCS-specific
sections and register descriptions, not the render command stream or older-generation
ring assumptions.

## Findings

### 1. BCS is a separate command streamer

Volume 10, section "Blitter (BLT) Engine Command Streamer", states that BCS is an
independent pipeline with its own command streamer and register set beginning at
0x20000. The BCS ring interface is separately documented in Volume 6, section
"Blitter Engine Command Interface" (printed pages 21-22).

The branch already defines the Haswell BCS ring register base at 0x22030 and BCS_MI_MODE
at 0x2209c for stale-ring containment. However, the active Haswell 2D accelerant does
not create or submit to that ring: get_2d_ring_buffer() returns NULL for Haswell,
intel_screen_to_screen_blit()/fill/invert use CPU raster helpers, and the Haswell
sync token is currently the synchronous counter-zero token. This is CPU rendering,
not hardware BCS acceleration.

### 1a. Exact BCS register definitions confirmed in Volume 2c

The register reference (printed pages 423-432) gives these Haswell BCS-specific offsets:
- BCS_HWSTAM: 0x22098
- BCS_MI_MODE: 0x2209c
- BCS_IMR: 0x220a8
- BCS_EIR: 0x220b0
- BCS_EMR: 0x220b4
- BCS_ESR: 0x220b8
- BCS_INSTPM: 0x220c0
- BCS ring registers: base 0x22030 (TAIL/HEAD/START/CTL at +0/+4/+8/+0xc).

BCS_MI_MODE at 0x2209c is also confirmed: bit 8 is Stop Ring and bit 9 is the
read-only Ring Idle status. The PRM requires software to set Stop Ring and then read
Ring Idle as 1 before considering the parser/ring stopped; software must clear Stop Ring
to resume. The existing stale-ring containment follows this stop-and-confirm ordering,
but intentionally retains/pins the aperture because parser idle alone does not recover
the previous instance's completion records or prove every prior buffer safe to reuse.

BCS_INSTPM is not a simple read-modify-write bitfield. Bits 31:16 are write masks
for the low control bits. Bit 6 is Memory Sync Enable and is non-persistent: software
must define it on every sync-flush request. Bit 5 is Sync Flush Enable and is cleared
by hardware when the sync flush completes. Reserved bits must remain zero. Therefore
a future implementation must build a correctly masked write from the PRM field table;
it must not copy the render INSTPM write sequence or write a raw low-bit value.

The BCS_HWSTAM register masks which BCS interrupt-status transitions generate a
hardware-status-page write; the corresponding interrupt-mask bit must also be unmasked.
At most one status bit may be unmasked for HWSP reporting. The BCS error identity,
mask, and status registers are separate from the sync-status path and must be sampled
for failure diagnosis. An error/fault must invalidate any assumption that a pending
sequence completed normally.

### 1b. Hardware-status-page reporting is not a sequence counter

Volume 6 lists a BCS `HWS_PGA` register and a separate Hardware Status Page
layout in the BCS mode-register section (printed page 28). The BCS interrupt
control section (printed pages 24-25) defines Sync Status as bit 24 of the BCS
interrupt status, and documents the corresponding HWSP write as the event that
makes CPU reads of graphics memory coherent after the blitter-cache flush and
invalidation.

The implementation must keep three concepts separate:

- the BCS Sync Status event (engine/cache completion);
- the HWSP status report selected by BCS_HWSTAM and the BCS interrupt mask;
- the driver's monotonically advancing submission sequence.

A status-page interrupt report is not, by itself, a unique per-submission sequence
value. The driver must establish the ordering and association between a submitted
work batch, its synchronizing flush, and the completion record it publishes. It
must also clear/rearm Sync Status exactly as required before the next HWSP-enabled
sync flush. Do not infer that a normal ring-head update or an arbitrary status-page
write proves a particular buffer's last-use sequence has completed.

The BCS `HWS_PGA` address encoding and the exact Haswell status-page dword layout
remain subject to a line-by-line check against the Haswell register reference
before runtime programming. The register's presence in Volume 6 is not sufficient
evidence to borrow a layout or offset from another generation.

### 1c. Haswell sync status and HWSP reporting are two different bit domains

The Haswell Volume 6 interrupt chapter (printed pages 24-25) distinguishes the
BCS interrupt identity bit from the HWSP-report selection bit:

- BCS interrupt identity bit 24 is **Sync Status**. It is asserted when the BCS
  parser completes a synchronizing flush, after the blitter engines have flushed.
  The resulting HW Status DWord write provides the documented blitter-cache
  flush/invalidate coherency point.
- In the common HWSP reporting table (printed page 38), **Sync Status is bit 2**
  in the hardware-status mask/report domain and is toggled on every SyncFlush
  event. This is not bit 24 of the HWSP mask.
- BCS_HWSTAM and BCS_IMR are separate controls. The HWSP reporting table
  describes which interrupt-status changes are copied into the status-page
  report when unmasked by HWSTAM; it does not turn the HWSP report into a
  monotonically increasing fence counter.

Consequently, code must not confuse BCS IIR bit 24 with HWSTAM report bit 2,
nor treat the toggled status bit as an arbitrary sequence number. A serialized
single-flight flush protocol can use the status transition as an event indication,
but the exact page dword location, write semantics, register address and
initialization ordering must be confirmed from the Haswell register reference
before implementation. For multiple in-flight submissions, use an independently
associated completion record only after the PRM-approved command ordering and
memory visibility have been established.

Volume 6 lists the BCS `HWS_PGA` and Hardware Status Page Layout in the BCS mode
register chapter (printed page 28), but the available extracted text does not
include the layout table itself. Do not substitute the VLV/IVB/Broadwell page
layout or register encoding for Haswell. The Haswell Volume 2c register PDF
must be checked directly for the exact BCS_HWS_PGA MMIO offset, address bits,
reserved bits, and page layout before programming it.

### 2. A ring HEAD/TAIL match is not a completion fence

The existing legacy wait_for_engine_idle() queues a flush on the legacy ring and polls
HEAD against TAIL. That can be a legacy ring-drain mechanism, but it must not be copied
as the Haswell BCS lifetime proof. Ring progress only establishes command consumption;
it is not the required BCS cache-coherency / completed-memory-operation signal.

For Haswell BCS, Volume 6, printed page 24, defines BCS interrupt/status bits:
- Bit 24, Sync Status: set when the instruction parser completes a flush with the
  sync-enable bit active in BCS_INSTPM. The event occurs after all blitter engines are
  flushed. The resulting hardware-status-page DWord write makes the CPU view of graphics
  memory coherent by flushing and invalidating the blitter cache.
- Software must clear this status bit before the next sync flush with HWSP write enabled.
- Bit 26, MI_FLUSH_DW notify interrupt: the associated fence Store QW completes before
  the interrupt.
- Bit 25 reports BCS command parser master error; bit 29 reports page fault with
  stepping/fault-repair distinctions.

Volume 6, printed page 28, describes BCS_INSTPM and explicitly identifies synchronizing
flushes as the mechanism for ensuring completion rather than mere parsing of rendering
instructions. The implementation must follow the exact BCS_INSTPM field definitions
and sequencing in Volumes 2b/2c; do not infer those bit encodings from another engine.

### 3. Command security and addressability

Volume 6, printed pages 31-34, distinguishes privileged GGTT memory from PPGTT memory.
Commands submitted directly through a kernel-owned ring are allowed to access the
appropriate privileged memory; commands inside non-secure user batch buffers have
privileged operations dropped or converted to NOOP. The ring, fence storage, and any
completion status page therefore must remain kernel-owned and inaccessible to untrusted
user command streams.

The completion design must specify whether each command address is GGTT or PPGTT and
must not assume that a user-space pointer is a valid GPU address. Keep the completion
record in a pinned, driver-owned GGTT allocation (or use the documented BCS HWSP
mechanism) and expose only a validated sequence number/status through shared info.

### 4. BLT packet and surface constraints

Volume 10, printed pages 7-8, establishes:
- command sequences are QWord aligned;
- non-tiled, non-monochrome operands use 4-byte stride granularity;
- XY destination X2/Y2 coordinates are exclusive;
- linear BLTs require non-zero width and height;
- supported color depths for the classical BLT engine are 8, 16, and 32 bpp.

Volume 10, printed pages 36-40, further requires:
- cacheable and uncached transfer rules must be respected; cacheable-to-cacheable
  transfers are not supported;
- cacheable operands do not snoop/invalidate CPU caches in the ordinary way;
- render and texture cache flushes are required when reusing BLT destination data as
  a texture source;
- overlapping source/destination linear BLTs with non-aligned pitches can be undefined;
  same-base overlap requires both pitches to be multiples of 64 bytes, otherwise use an
  intermediate surface;
- reserved fields must be written as zero.

Volume 10, printed pages 41-43, says linear pitch is in bytes while tiled pitch is in
DWords with tile-width granularity. The current HD 4600 CPU fallback intentionally
accepts only the validated linear framebuffer representation. A future BCS path must
encode and validate surface tiling, pitch units, base alignment, color depth, bounds,
and overlap before packet submission.

The branch now contains a pure helper header,
`headers/private/graphics/intel_extreme/intel_haswell_bcs.h`, which records the
verified register offsets, constructs the masked BCS_INSTPM sync-flush write, and
provides wrap-safe nonzero sequence-number arithmetic. Unit-test cases were added for
the encoding and sequence comparison. These helpers are scaffolding only: they do not
program BCS_INSTPM, allocate a HWSP, submit a command, or establish a hardware fence.

## Required BCS implementation architecture

1. **Kernel-owned BCS ring lifecycle**
   - allocate a ring in GGTT with documented size/alignment and a guard gap;
   - verify BCS is disabled/idle before initialization; never commandeer a firmware ring
     whose in-flight completion record is unknown;
   - program BCS ring HEAD/TAIL/START/CTL in PRM order and verify readback/status;
   - keep BCS state separate from the existing primary/render ring state;
   - serialize producers and track ring wrap/space without overwriting unread commands.

2. **Kernel-owned completion storage**
   - allocate and pin a BCS hardware status/fence page for the lifetime of the ring;
   - maintain a monotonically increasing 32-bit sequence number with wrap-safe
     comparison, never use a constant zero token for asynchronous work;
   - emit the documented BCS synchronizing-flush/HWSP sequence after submitted BLTs;
   - clear BCS Sync Status before rearming the next sync flush as required by the PRM;
   - publish completion to shared info only after observing the matching HWSP value and
     required Sync Status/cache-coherency condition;
   - do not use a CPU SFENCE, ring HEAD/TAIL equality, or interrupt arrival alone as a
     substitute for BCS completion.

3. **Buffer lifetime**
   - record the last BCS sequence that references every source, destination, ring, and
     fence allocation;
   - defer unpin/free/reuse until the matching completion has been observed;
   - on timeout, parser error, page fault, or uncertain status, quarantine the allocations
     and keep the GGTT aperture pinned; never report a timed-out fence as complete;
   - drain BCS before ring teardown, suspend/resume, mode changes that replace surfaces,
     and driver unload.

4. **Haiku engine ABI**
   - allocate nonzero monotonically advancing sync_token counters;
   - sync_to_token waits for the requested counter, not merely the latest HEAD/TAIL;
   - release_engine submits/records a fence after all commands covered by that release;
   - intel_wait_engine_idle_status waits for the latest submitted BCS sequence;
   - all shared completion state must be process-shared and protected against races
     between accelerant clones and kernel teardown.

5. **Validation and tests**
   - pure tests for ring wrap, guard-gap accounting, command alignment, sequence wrap,
     timeout, parser fault, and stale-completion rejection;
   - command packet golden tests for every supported 8/16/32-bpp operation;
   - surface tests for bounds, stride granularity, tiled/linear units, and overlap cases;
   - lifecycle tests proving allocations remain pinned before completion and become
     reclaimable only after the exact matching completion;
   - hardware tests on 8086:0412 for copy/fill/invert, rapid reuse, clone concurrency,
     suspend/resume, and forced timeout/error recovery.

## Current blockers / explicit non-claims

- The branch has stale-BCS detection/containment but no active Haswell BCS ring setup.
- The Haswell 2D path is CPU-side; no genuine BCS completion fence currently exists.
- BCS_INSTPM offset and bits 6 (Memory Sync Enable), 5 (Sync Flush Enable), and the
  upper-word write-mask semantics are now confirmed against Volume 2c. The BCS HWSP
  layout/address programming, BCS interrupt identity routing, and complete stop/idle
  sequence still need a line-by-line cross-check against the remaining register and
  programming sections before writing runtime command/register code.
- No compile, unit-test, emulator, or HD 4600 hardware validation is claimed here.

This is the implementation contract for the next code phase, not a claim that the BCS
engine has been implemented.
