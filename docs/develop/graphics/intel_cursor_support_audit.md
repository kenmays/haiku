# Intel integrated graphics hardware cursor support audit

Branch: `work/haswell-0412-2d-foundation`

This audit covers the accelerant cursor entry points in
`src/add-ons/accelerants/intel_extreme/cursor.cpp`, the Haswell register
helper in `haswell_cursor.h`, and the cursor register definitions and
allocation metadata in the private Intel graphics headers and kernel driver.

## Current implementation inventory

| Platform range | Current code path | Assessment |
| --- | --- | --- |
| Gen2 (i830/i845/i865 family) | Legacy global cursor registers, two-color AND/XOR image, palette, physical cursor base, size register | Legacy path exists; needs per-device validation of cursor size, memory address, alignment, and supported dimensions. |
| Gen3–Gen6 (915 through Ironlake/Sandy Bridge) | Same legacy path as Gen2 | Not a generation-correct implementation. It always uses the Pipe A cursor register constants, writes the legacy size register, and does not route to the active display pipe. Requires register/format audit before claiming support. |
| Gen7 Ivy Bridge, Valleyview, Cherryview | Previously fell through to the legacy path | Now fails closed in shape/move/show entry points. Ivy Bridge uses CUR_FBC_CTL at the legacy CURSIZE offset; writing a size value there is unsafe. Valleyview/Cherryview also need their own pipe/register mapping. |
| Gen7.5 Haswell | Dedicated per-pipe implementation using CURACNTR/CURABASE/CURAPOS, CUR_FBC_CTL, and CURASURFLIVE | Implemented for the currently supported Haswell A/B/C pipes. Includes ARGB and AND/INVERT conversion, position encoding, vblank retirement, and GGTT surface validation. Requires hardware validation. |
| Gen8–Gen11 | Previously fell through to the legacy path | Now fails closed rather than programming the wrong legacy register layout. Must implement platform-specific cursor register routing and buffer configuration. |
| Gen12 / Alder Lake and newer | Previously fell through to the legacy path | Now fails closed. Cursor instances and arbitration differ; later hardware adds additional instances, including a fourth cursor instance on Tiger Lake. Xe2-specific device classification and cursor capability data are not yet complete. |

## Confirmed issues

1. **Pipe A is hard-coded in the legacy path.** The generic constants
   `INTEL_CURSOR_CONTROL`, `INTEL_CURSOR_BASE`, `INTEL_CURSOR_POSITION`,
   and `INTEL_CURSOR_SIZE` resolve to the A cursor register block. The
   accelerant can construct multiple pipes, but legacy cursor operations do
   not identify the active pipe. A cursor may therefore be programmed on a
   pipe that is not driving the display.

2. **Legacy register programming is not safe on Ivy Bridge and later.**
   Linux i915 identifies `0x700a0` as `CURSIZE` for 845/865, but as
   `CUR_FBC_CTL` on Ivy Bridge and newer. The old path writes a packed
   width/height value to that offset. The accelerant now rejects the
   non-Haswell Gen7+ path before shape, move, or visibility writes.

3. **Legacy cursor buffer updates are not retired before overwrite.** The
   non-Haswell shape path disables the control register and immediately
   overwrites cursor memory. It does not wait for the correct pipe's vblank
   or verify that the live cursor surface has retired. This is not an
   acceptable buffer-lifetime guarantee for multi-buffer or teardown work.

4. **Legacy cursor operations have no per-pipe lifecycle state.** The
   Haswell path has retirement tracking and pipe-qualified vblank
   notifications; the legacy path has neither.

5. **Bitmap support is Haswell-only.** `intel_set_cursor_bitmap()` rejects
   all other groups. The non-Haswell path only accepts the two-color
   AND/XOR shape API.

6. **Legacy shape input validation was incomplete.** Zero dimensions,
   invalid hotspots, and null mask pointers were not rejected before
   dereferencing. The legacy shape path now validates these values.

7. **The Haswell implementation is not a generic Gen7+ implementation.**
   Its register offsets, surface alignment, FBC programming, and retirement
   rules are specific to the Haswell implementation. Reusing it on Ivy
   Bridge, Valleyview, Cherryview, or later platforms is not justified.

## Legacy cursor safety correction

The non-Haswell cursor surface base is no longer synthesized from the
framebuffer aperture base plus `cursor_buffer_offset`. That offset is only
initialized by the Haswell allocator and was zero for the separately
allocated legacy cursor surface.

The legacy address resolver now uses the allocator-returned physical/DMA
address for Gen2 and derives a GGTT offset from the actual cursor mapping for
Gen3–Gen6. Both paths validate non-null backing, 4 KiB alignment, 32-bit
addressability, and aperture bounds where applicable. Cursor image stores are
fenced before the base register is armed, and the base write is posted before
the cursor is enabled.

The current legacy two-color programming entry points are now restricted to
Gen2. Gen3–Gen6 are fail-closed until their 32bpp cursor modes and per-pipe
register routing are implemented. This is an intentional reduction in
advertised functionality: the former common path wrote a legacy two-color
control value and the old size register to generations that require different
cursor programming. Gen2 itself still needs device-specific validation,
especially the distinction between i830 and the 845/865 `CURSIZE` layout.

## Register-layout groundwork added

The new `intel_cursor_registers.h` helper describes the register blocks
without enabling a runtime path:

- 845/865: Pipe A legacy cursor control/base/position and the dedicated
  `CURSIZE` register; descriptor marks physical-address allocation.
- i9xx: legacy A/B cursor blocks, with no assumed size or live-surface
  register.
- G4x: A/B blocks plus the live-surface status register.
- Ivy Bridge layout: A/B/C cursor blocks, with B/C relocated to
  `0x71080` and `0x72080`, plus per-cursor FBC and live-surface offsets.
- Cherryview: the distinct C cursor block at `0x700e0`.
- Tiger Lake layout: the additional D cursor block at `0x73080`.

Absent registers are represented as zero and paired with explicit capability
flags; callers must not infer that a register exists from an offset alone.
Regression checks cover valid pipe instances, offsets, capability flags, and
rejection of nonexistent cursor instances.

This is deliberately **descriptor groundwork only**. The accelerant still
does not consume these descriptors for Gen2–Gen6 or Gen8+; no new runtime
cursor generation is being advertised as supported by these commits.

## Linux i915 cross-check: Gen2 and i9xx cursor rules

A source-level comparison against Linux i915's current cursor implementation
adds several concrete constraints that must be reflected in any future
runtime path:

- **845G/865G are not the generic Gen2 path.** i915 uses a dedicated ARGB
  cursor update routine for these chipsets. It programs the stride encoding,
  accepts widths in 64-pixel increments, permits independently sized heights,
  and changes base/size/stride only while disabled. The current Haiku Gen2
  path is a two-color AND/XOR path, so it must not be described as equivalent
  to the 845/865 ARGB implementation.
- **i830 and i85x have distinct allocation alignment requirements.** i915
  documents 16 KiB physical alignment for i830 (Almador erratum) and 256-byte
  physical alignment for i85x. The i9xx family uses a 4 KiB physical
  alignment requirement (with a 64 KiB workaround alignment on affected
  VT-d configurations). The current generic 4 KiB Gen2 check is therefore
  insufficient to certify all Gen2 devices.
- **i9xx cursor control is a different 32bpp format.** i915 programs the
  ARGB/AND-XOR 32bpp mode and supports square 64, 128, or 256 pixel cursors
  on the ordinary i9xx path. It also requires the cursor stride to equal
  width times four. The IVB+ FBC-capable path permits a non-square height
  only from 8 lines through the selected cursor width; otherwise height
  must equal width.
- **Pipe routing changes with generation.** On pre-Gen5 non-G4x i9xx hardware,
  the cursor control includes an explicit pipe-select field. Gen5+ and G4x
  use the cursor instance associated with the pipe. The i9xx register block
  is therefore not safely usable as a single global Pipe A cursor.
- **CHV pipe C has a documented edge-position hazard.** Linux i915 rejects a
  Cherryview pipe-C cursor positioned across the left edge because it can
  trigger a pipe underrun. A future CHV implementation must carry this
  platform-specific position restriction.

These rules are based on Linux i915 implementation details and are
cross-checks, not a replacement for Intel's platform programming reference
manuals. In particular, they do not establish that the existing Haiku
allocation API returns a suitable physical address or mapping for each
platform; that must be verified independently before enabling programming.

## Generation-specific legacy capability metadata

The new `intel_cursor_capabilities.h` records the i915-derived legacy
constraints as pure validation helpers, without connecting them to MMIO:

| Platform | Minimum physical alignment | Cursor constraints represented |
| --- | ---: | --- |
| i830 | 16 KiB | 32bpp cursor, early pipe-select control |
| i85x | 256 bytes | 32bpp cursor, early pipe-select control |
| i915/i945 | 4 KiB; 64 KiB with the VT-d workaround | 32bpp cursor, early pipe-select control |
| i845/i865 | 32 bytes | ARGB stride field, independent height, width in 64-pixel increments |
| G4x | 4 KiB; 64 KiB with the VT-d workaround | Pipe-local cursor registers |
| Gen5/Gen6 | 4 KiB; 64 KiB with the VT-d workaround | Pipe-local cursor registers |

The helper validates i845/i865's supported stride values (256, 512, 1024,
2048 bytes) and ensures each stride can contain the requested 32bpp row.
For ordinary i9xx cursor paths it accepts only square 64, 128, or 256 pixel
images and requires stride to equal width times four. It intentionally does
not model FBC-capable Ivy Bridge+ variable-height rules; those require a
separate capability path and must not be accidentally inherited by this
legacy descriptor.

Regression cases were added to the existing Intel accelerant test source for
the alignment choices, VT-d override, i845 width/stride constraints, i9xx
dimensions and stride, pipe-routing capability, and invalid platform values.
The same header now includes pure i9xx control/position encoders:
64/128/256-pixel ARGB mode selection, optional pre-Gen5 non-G4x pipe-select
encoding, and signed 15-bit X/Y position fields. Gen5 and Gen6 metadata are
separate; Gen6 carries the Sandy Bridge trickle-feed-disable requirement.
Tests cover each mode, pipe-select range, signed position, and out-of-range
coordinates. The i845-specific helpers also encode the legacy ARGB cursor control
register's 256/512/1024/2048-byte stride selector and the independent
width/height size register fields. They reject widths that are not multiples
of 64 pixels, unsupported stride values, undersized rows, and dimensions
outside the documented size fields. Regression cases exercise these
register values and rejection paths. These encoders remain validation
groundwork, not active MMIO programming.

The helpers are not yet consumed by `cursor.cpp`; the legacy runtime path
remains Gen2-only and Gen3–Gen6 remain disabled.

## Required work before broad support can be claimed

- Define a cursor capability descriptor per display generation/platform:
  register block and per-pipe offsets, supported formats, size limits,
  alignment, address type, stride rules, FBC behavior, position encoding,
  and cursor instance count.
- Determine the active pipe from the actual display/CRTC route, not from a
  global Pipe A constant. Reject ambiguous multi-pipe routing until the
  cursor API and shared state are pipe-aware.
- Separate legacy 2-color cursor programming from 32-bit ARGB cursor
  programming. Validate alpha/premultiplication and byte order for each
  hardware format.
- Add a common retirement contract: disable/update, flush posted MMIO,
  wait for that pipe's subsequent vblank, verify the hardware live-surface
  state where available, then permit memory overwrite or release.
- Make modeset, DPMS, suspend/resume, clone accelerant, and teardown paths
  preserve cursor backing allocations until retirement is proven.
- Add pure unit tests for each platform descriptor and register encoder,
  then run Haiku builds and hardware tests on representative machines.

## Immediate safety change

The legacy path is now blocked for non-Haswell Gen7+ devices. Haswell remains
handled by its dedicated implementation. Gen2–Gen6 remain on the legacy
implementation but are **not certified** by this audit; the pipe routing,
addressing, size-register applicability, and lifetime issues above must be
resolved before describing those generations as fully supported.

## Reference register evidence

Linux i915 register definitions distinguish the 845/865 `CURSIZE` register
from Ivy Bridge+ `CUR_FBC_CTL`, identify the live-surface register on G4x+,
and list distinct cursor register instances for CHV, IVB, and TGL. The
i915 display code also restricts cursor sizes and applies FBC height rules
according to generation. These are useful cross-checks, not substitutes for
the relevant Intel platform programming reference manuals.
