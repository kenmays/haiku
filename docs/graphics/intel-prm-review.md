# Intel Graphics PRM review notes

Status: first-pass source-of-truth review; not a claim of complete validation across all generations.

## Authority and source hierarchy

Use Intel's public Programmer's Reference Manuals (PRMs) as the primary authority for
register fields, command semantics, display sequencing, memory formats, and per-platform
capabilities. Select the exact platform/family volume rather than carrying register
definitions forward across generations. Intel's PRM index is:

- https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html
- Haswell family landing page:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2013.html
- Haswell Volume 11a, Display:
  https://cdrdv2-public.intel.com/690989/intel-gfx-prm-osrc-hsw-display.pdf

Use the matching PRM volumes for each subsystem:
- Configurations: device/platform capabilities and supported combinations.
- Memory Views / Memory Data Formats: surface layout, tiling, alignment, and formats.
- Command Stream Programming and Blitter: BCS command programming and completion semantics.
- Display: pipe/plane/cursor, register definitions, latching, clocking, and modeset sequences.
- Workarounds: stepping-specific restrictions and required workarounds.

Linux i915 is useful as a corroborating implementation and errata/workaround reference,
but is not a substitute for the Intel PRM. Where the PRM is silent or ambiguous, record
the uncertainty and avoid guessing register behavior.

## Haswell PRM findings applied to this branch

### CDCLK platform classification

Haswell Volume 11a, pages 147-148 and 178-179, distinguishes:
- Haswell non-ULT/non-ULX: 450 MHz or 540 MHz, subject to the CDCLK limit fuse.
- Haswell ULT: 450 MHz.
- Haswell ULX: 337.5 MHz.
- If the CDCLK limit fuse is set, use 450 MHz.

The previous branch helper classified every 0x0Axx Haswell device as the 337.5 MHz
case. That incorrectly conflated ULT and ULX. The helper now identifies ULX only by
device IDs 0x0A0E and 0x0A1E, while retaining the ULT family classification separately.
Regression coverage distinguishes ULT, ULX, and non-ULT parts.

The runtime path only reads the current LCPLL/fuse state. It does not change CDCLK.
The PRM says CDCLK frequency selection is a boot/resume operation that must occur
before any pipe, port, plane, or audio function is enabled; a future clock-programming
path must implement the full PRM sequence and update dependent watermark/line-time state.

### Pipe and plane behavior

Haswell Volume 11a, pages 139 and 229-233, specifies one primary plane, one sprite
plane, and one cursor per display pipe, with a fixed blend order: primary, sprite,
cursor. Plane control is not simply immediate state: the active cursor control and
cursor FBC control are updated with CUR_BASE at vblank (or when the pipe is disabled).
The sprite/primary plane control state is likewise latched with the surface-base update.

Any buffer retirement implementation must therefore distinguish:
- a posted MMIO write from a completed active-register update;
- a vblank notification from proof that the specific surface is no longer live;
- the programmed surface address from the live surface address.

The Haswell cursor implementation uses a pipe-specific vblank wait and live-surface
readback before releasing/reusing its backing allocation. Keep that lifetime rule.

### Display-mode sequencing and limits

Haswell Volume 11a, pages 146-154 and 159 onward, makes supported modes conditional on
all of the following, not just the nominal resolution:
- maximum pipe pixel rate (including plane ratios and panel-fitter scaling);
- port link rate and port pixel rate;
- memory read bandwidth;
- watermark limits.

The DisplayPort enable/disable sequences also require ordering across power wells,
PLLs, DDI buffers, link training, pipe configuration, planes, and panel backlight.
A mode-set path must not treat a successful register write as proof that a port or
pipe reached its required status.

The PRM documents a multi-pipe plane-enable workaround when transitioning from no
pipes or one active pipe to multiple pipes. The implementation must be checked against
the relevant sequence before enabling a second pipe's planes.

### Backlight

Haswell Volume 11a, page 201, lists the CPU display backlight registers
(BLC_PWM_CTL, BLC_PWM2_CTL, BLC_PWM_DATA, and BLC_MISC_CTL). The south display-engine
section separately describes LPT-H and LPT-LP backlight modulation and panel power
sequencing. Do not assume that CPU PWM and PCH PWM share the same clock source,
increment, mux, polarity, or sequencing requirements.

## Remaining audit work

- Cross-check every Haswell cursor/sprite/primary register field against Volume 11a,
  including reserved bits, format encodings, stride/alignment, and latch conditions.
- Cross-check Haswell BCS command construction and completion against Volume 10
  (Blitter), Volume 6 (Command Stream Programming), and Volume 5 (Memory Views).
- Audit the complete Haswell modeset path against the ordered enable/disable sequences,
  including failure rollback, panel power, backlight, and multi-pipe transitions.
- Repeat the same subsystem-by-subsystem review against the correct PRM for each
  supported generation. Do not treat Haswell register definitions as generic Gen7+.
- Record document revision, page/section, platform applicability, and code/test coverage
  for each register-level conclusion.

This document records a first-pass review and the specific CDCLK correction committed
with it; it does not certify all Intel generations or claim hardware validation.
