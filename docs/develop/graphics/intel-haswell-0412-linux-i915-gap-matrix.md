# Haswell 8086:0412 CPU-only 2D scope and Linux i915 gap matrix

Date: 2026-12-04  
Target: Intel HD Graphics 4600, PCI ID 8086:0412  
Haiku branch: `work/haswell-0412-2d-foundation`

## Scope decision

The HD 4600 2D accelerant path is CPU-only. It does not submit render or
blitter command buffers. The display engine remains hardware-driven: scanout,
vblank, cursor, sprite planes, and supported overlay/display functions are
separate from CPU rasterization.

This is not a claim of feature parity with Linux `i915`. Linux `i915` is a
full DRM driver for Intel rendering and display engines, not merely a CPU
framebuffer blitter.

## Implemented in this branch (source-level)

- Synchronous CPU screen-to-screen copy, including horizontal and vertical
  overlap, using memmove semantics.
- CPU solid rectangle fill, destination invert, and one-row span fill.
- 8-, 16-, and 32-bit linear framebuffer storage; 15-bit Haiku color modes use
  16-bit storage.
- Framebuffer pointer/offset identity, aperture extent, pitch, dimensions,
  format, and rectangle bounds are checked before access.
- Haswell engine lock serializes CPU raster work with mode changes even when
  no BCS ring metadata exists. Engine release and idle checks issue `SFENCE`
  before publishing completion so write-combining framebuffer stores are
  ordered. Completion tokens are synchronous (counter zero).
- No BCS ring backing, completion page, userspace sequence ioctl, or BCS
  allocation sequence accounting remains in the HD 4600 2D path.
- Initialization checks for a stale enabled BCS ring. If found, it stops ring
  fetches where possible, pins the GGTT aperture, and refuses initialization:
  an old completion record cannot be authenticated after an unclean teardown.
- `HaswellCpuRasterTest` covers upward/downward and leftward/rightward
  overlapping copies, diagonal overlap, padded pitches, fill, invert, bounds
  rejection, and 8/16/32-bit pixel widths.

## Deliberate limitations of CPU-only 2D

- Linear surfaces only. No X/Y tiled surfaces, swizzling, or hardware fence
  mapping is used by the CPU raster path.
- Operations target the active framebuffer. This is not a general offscreen
  GEM object API.
- No BCS, RCS, VCS, VECS, compute, GPU scheduling, GPU contexts, batch parser,
  GPU execution fences, or hardware BLT acceleration is exposed by this path.
- No claim is made that CPU-only 2D can reproduce the throughput or feature set
  of the HD 4600 GPU.

## Linux i915 comparison

| Area | Linux i915 on Haswell | Haiku CPU-only path | Gap / decision |
|---|---|---|---|
| 2D copy/fill | BCS engine and command submission | CPU copy/fill/invert/spans | CPU functional coverage only; no GPU throughput |
| GPU submission | GEM execbuffer, per-context state, parser, engine scheduling | No GPU submission from 2D accelerant | Intentionally omitted |
| Memory objects | GEM objects, object lists, residency/binding, references | GART allocations and owner-team registry | No GEM handles, relocations, per-context address spaces |
| GPU address space | Haswell uses GGTT (pre-Gen8); later generations add PPGTT | GGTT aperture only | No per-context GPU VM |
| CPU/GPU coherency | i915 tracks object domains, fences, tiling and CPU access | Linear CPU writes plus ordered store drain | No GPU-domain transitions; no tiled CPU mapping |
| Display | DRM/KMS CRTCs, planes, encoders, connectors, atomic state | Haiku accelerant mode/pipe/port and Haswell plane code | No DRM atomic API or equivalent userspace transaction model |
| Power | Runtime PM, power-domain references, forcewake, GT/display handling | Haiku-specific power-well and DPMS paths | Not feature-equivalent to i915 runtime PM |
| Validation | Kernel selftests and IGT coverage | Haiku unit tests plus device testing | Expand CPU raster tests and validate on 0412 hardware |

Linux references:
- `Documentation/gpu/i915.rst`: GEM, command submission, engines, contexts,
  GGTT/PPGTT and memory management.
- `Documentation/gpu/drm-kms.rst`: framebuffer, plane, CRTC, encoder,
  connector and atomic display state.

## Allocation lifetime audit (follow-up)

The Haswell overlay accelerant already serializes its public legacy-buffer
release and pipe-token bind/unbind operations with the shared
`accelerant_lock`. It rejects release while a pipe record still references the
buffer, and retires the legacy sprite before freeing its current scanout
buffer. The cursor allocation is kernel-owned (not user-freeable) and is
tracked separately.

The kernel `INTEL_FREE_GRAPHICS_MEMORY` path now checks a kernel-owned
display-reference count under the same allocation-registry semaphore used by
pin and unpin. It returns `B_BUSY` while any display plane retains the
allocation. This avoids an unlocked scan of accelerant-shared plane records
and does not reacquire the accelerant benaphore from inside the ioctl. See
the kernel-owned reference section below for the transition and failure
semantics.

## Kernel-owned display allocation references

The HD 4600 allocation registry now maintains a kernel-owned display reference
count for each user-freeable graphics allocation. The pin/unpin ioctls accept
only allocations owned by the calling team and serialize reference changes
with the registry lock. The same lock protects the free path: freeing an
allocation with a nonzero display reference returns `B_BUSY`. Reference
increments reject overflow and unbalanced releases are rejected.

The legacy Haswell sprite path acquires a kernel reference before publishing
the surface address to MMIO, retains it through uncertain programming or
retirement, and releases it only after staged control/surface and live surface
readback prove the plane is disabled. The pipe-qualified sprite path acquires
one reference per pipe at buffer bind, drops it on a safe pre-program unbind,
and releases it after each pipe independently proves retirement. If unpin
fails, the software record is restored to a pinned state rather than losing
the allocation identity. Multiple pipes can therefore hold independent
references to the same allocation.

The kernel-owned cursor allocation is not user-freeable; device teardown now
also retains the GGTT mapping if the shared cursor state still says it is
visible. This complements the per-allocation reference count without exposing
kernel allocations to user pin ioctls.

The Haswell cursor retirement path posts the disable to the matching
pipe, drains that pipe's vblank semaphore after the MMIO posting read, waits
for a subsequent pipe-specific vblank, and verifies the live cursor surface
register is zero. Draining after the disable is armed deliberately discards
any interrupt that raced with the register writes; the wait therefore cannot
mistake a pre-disable event for retirement.
Repeated show and hide requests also retry the corresponding hardware
transition instead of assuming the shared requested-visibility flag proves
the cursor's live register state. This applies both to the single
active cursor path and to hidden/no-buffer cleanup across active pipes. A
timeout, missing pipe semaphore, or nonzero live surface is treated as
failure; callers must not overwrite or release cursor backing memory on that
result.
The hidden-cursor restore path also uses pipe-specific vblank and
live-surface-zero verification before clearing
`haswell_cursor_retirement_pending`; a posted register write alone is not
accepted as proof that scanout has stopped fetching the cursor surface.


Haswell overlay buffers are written through the mapped GGTT aperture. The
accelerant now issues SFENCE after initializing a new sprite allocation and
before programming either legacy or pipe-qualified sprite registers, ensuring
write-combining CPU stores are drained before the display fetch engine can
consume the surface.

HaswellDisplayReferenceTest covers multi-pipe reference accounting,
unbalanced release, free eligibility, and overflow rejection. A host C++11
harness compiled the counter helper with warnings-as-errors and passed. This
is a focused helper test, not a full Haiku build or a hardware test.

## Process-exit allocation cleanup (open implementation item)

Haiku exposes private kernel hooks `start_watching_team()` and
`stop_watching_team()` in `headers/private/kernel/team.h`. The watcher is
called from `team_delete_team()` after the team has no threads and has been
removed from the team table, but before its images and address space are
removed. This provides an owner-exit notification point, but it is not yet
safe to wire directly into this driver.

The driver currently destroys its global `gLock` during `uninit_driver()`.
A team watcher can already have been dequeued from the team's watcher list
when `stop_watching_team()` is attempted; the API does not provide a
synchronous cancellation/join guarantee for that in-flight callback. A
callback could therefore execute after driver teardown has destroyed its lock
or unloaded its code. Registering it with a raw `intel_info*` would create a
use-after-free risk. The callback also runs before the exiting team's address
space is removed, so notification alone is not a mapping-revocation proof.

A correct implementation needs a kernel-supported watcher cancellation or
callback-drain contract (or another lifetime mechanism that pins the driver
module and callback state), plus authenticated per-display-reference
retirement so another team cannot decrement a dead owner's reference by
guessing an allocation base. Until those mechanisms exist, the driver keeps
the current fail-closed behavior: it retains the GGTT aperture and allocation
registry when user allocations remain at device teardown. Do not substitute
an unsynchronized team watcher for this pin.

## Required validation before calling this complete

1. Build the accelerant, kernel driver, and all tests with the Haiku build
   system for the target architecture.
2. Run `HaswellCpuRasterTest` and the existing Haswell display, sprite, cursor,
   EDID, and watermark tests.
3. On 8086:0412 hardware, test overlapping copy in all directions, all supported
   pixel widths, large rectangles, clipped/rejected coordinates, and mode
   changes during engine acquisition.
4. Confirm normal initialization sees BCS disabled and that a deliberately
   enabled stale BCS ring causes safe refusal with the GGTT pinned.
5. Verify no CPU raster operation writes the BCS or render ring tail and that no
   BCS completion-page or sequence ioctl is present in the ABI.
6. Measure CPU raster throughput and responsiveness at common modes. CPU-only
   2D may be slower than the former hardware BLT path; correctness and safety
   take precedence.

Validation status: the user reported a successful build and
8086:0412 hardware exercise for an earlier CPU-only revision. The later
modeset/CPU-raster serialization, write-combining `SFENCE` ordering, cursor
retirement, and teardown-lifetime changes were committed afterward and still
require a fresh build and hardware exercise. Source-level review and focused
host-side helper tests do not substitute for that validation.


## Cursor teardown lifetime guard

- The shared `haswell_cursor_retirement_pending` flag is set before a Haswell cursor
  retirement/restore transaction that can leave hardware state uncertain.
- A successful pipe-qualified disable (including the live-surface-zero check)
  clears the flag. Power-well, vblank, or live-register failures leave it set.
- Kernel device teardown treats this flag as a display-memory reference and
  retains the GGTT aperture plus register/shared areas. This covers the case
  where software visibility is already false but stale or partially programmed
  cursor hardware may still fetch the cursor surface.


## Accelerant teardown ordering

- The primary accelerant retires Haswell cursor and legacy sprite planes while
  holding `accelerant_lock`, then releases the RAII lock scope before
  destroying the shared lock. Lock-acquisition failure sets the shared cursor
  retirement-pending guard so kernel teardown retains display mappings.
- If cursor retirement cannot discover a unique pipe route, it falls back to
  disabling and verifying every enabled pipe before clearing the pending guard.
- Pipe-qualified overlay records remain independently pinned unless their own
  token-qualified retirement confirms staged and live surface addresses are
  zero and the kernel reference is released.
