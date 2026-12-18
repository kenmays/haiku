Alder Lake display and CPU-raster blockers
===========================================

Scope and current decision
--------------------------

Alder Lake is not a single display-IP target. Linux i915 identifies Alder
Lake-S as display version 12 and Alder Lake-P as display version 13 (Xe-LPD),
while both use Gen12-class graphics. Haiku's current INTEL_GROUP_ALD /
INTEL_MODEL_ALDM taxonomy represents the mobile Alder Lake-P class; it does
not define a separate Alder Lake-S model. Do not use Graphics Generation()
as a proxy for display IP version.

DeviceType::DisplayIPVersion() now reports 1200 for Tiger Lake and 1300 for
the represented Alder Lake-P group. This is classification metadata only.
The CPU-only 2D engine remains fail-closed on Alder Lake: the live Gen12+
scanout validator admits Tiger Lake only. Do not relax that gate until a
separate display-version-13 implementation is complete.

Documentation availability
--------------------------

Intel's public Graphics for Linux PRM index lists public manuals for Tiger
Lake, Rocket Lake, Lakefield, DG1, and earlier families, but does not list
an Alder Lake graphics/display PRM collection:
https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html

This is a material documentation gap. Alder Lake platform datasheets remain
useful for processor, memory-controller, PCI, and power-interface details,
but do not replace the display IP 13 register/sequence specification.
Linux i915 references to Intel Bspec sections and Intel-authored patches are
corroboration, not a substitute for exact register fields, reset values,
stepping notes, and programming sequences.

Findings from Intel/Linux display source review
-----------------------------------------------

1. Display IP split

Linux i915 platform definitions classify Alder Lake-S with display version
12 and Alder Lake-P with display version 13. Haiku's current ALD group
represents ADL-P. Any future Alder Lake-S PCI support must be modeled
separately; do not merge it into the current ALD-P group based on
Generation() == 12.

2. DBUF is not the Tiger Lake profile

Linux i915 selects a separate adlp_compute_dbuf_slices() path for display
version 13 rather than tgl_compute_dbuf_slices(). Display version 13 also
has DBUF overlap detection and platform-specific MBUS joining behavior.
Haiku's Tiger Lake assumptions of two slices, fixed per-pipe buffer
configurations, fixed watermark values, and fixed tracker-service settings
are not evidence of a valid ADL-P allocation.

Derive the actual DDB slice topology, per-pipe/plane allocation, overlap
rules, watermark levels, and tracker configuration from the display version
13 specification. A one-primary-plane software-rendering profile may
simplify allocation, but still needs sufficient DDB for worst-case fetch
latency and memory bandwidth.

3. Display Page Tables (DPT)

Linux i915 identifies DPT support as a display-version-13 capability
(HAS_DPT). Haiku's current scanout path assumes the primary-plane surface
address refers to its existing GTT/aperture allocation. Before reusing that
assumption on ADL-P, determine whether the plane address mode is GGTT-based
or DPT-based, how the DPT base and entries are configured, page size and
alignment, address width, cacheability/coherency, and invalidation sequence.

Until this is established, a framebuffer address that passes the generic
Gen12 plane validator is not sufficient to authorize CPU writes or display
scanout on ADL-P.

4. Pipe arbitration

Linux i915 applies Alder Lake-P workaround Wa_22012358565 by setting
PIPE_ARB_USE_PROG_SLOTS when DISPLAY_VER == 13. Haiku does not currently
implement a PRM-backed display version 13 pipe-arbitration profile. Required
arbitration slots and underrun workarounds must be derived from the correct
ADL-P specification and stepping. Do not copy Tiger Lake DBOX/MBUS constants.

5. Watermarks and memory bandwidth

Linux i915 has a distinct display-version-13 path for DBUF allocation and
hardware SAGV watermarks. ADL-P must account for its memory configuration
(DDR4/DDR5/LPDDR variants), controller topology, memory latency, SAGV
transitions, and display bandwidth. Static Tiger Lake WM0 values and a
fixed DBUF allocation do not establish safe operation. Implement a
platform-specific policy or conservative firmware-state validation that
proves every active plane fetch is covered.

6. Power wells and clocks

ADL-P uses a different power-domain organization from Tiger Lake. Identify
the fuse-supported display domains, request and verify domains required by
each enabled pipe/port, and avoid MMIO reads from powered-off domains.
CDCLK PLL ratios, voltage levels, RAWCLK source, and power-well sequencing
need independent ADL-P validation. Tiger Lake PG1-PG5 dependencies and
fuse-distribution assumptions must not be reused without matching ADL-P
authority.

7. PHY and Type-C

ADL-P has platform-specific Type-C PHY ownership and DDI programming.
Linux i915's DDI path sets ADL-P Type-C PHY link-rate and ownership fields,
with behavior dependent on Thunderbolt alternate mode. A valid CPU
framebuffer does not prove safe link training. Keep connector/modesetting
support separate from CPU-raster admission and require a complete port/PHY
implementation.

8. Plane, cursor, and scanout layout

The generic Gen12 validator checks a universal primary-plane snapshot:
format, linear tiling, stride, surface address, offset, size, position, color
processing, watermark state, and buffer configuration. Its unit test
includes an Alder Lake-sized stride limit, but this only tests arithmetic
and layout bounds. It does not validate display IP 13 register programming,
DPT translation, DDB allocation, or platform state.

The wider ADL-P stride field (12-bit units of 64 bytes, up to 128 KiB) must
be confirmed against the applicable Intel specification before live
admission. Verify secondary planes and cursor allocation explicitly. The
Tiger Lake profile's secondary-plane/cursor rejection is in its
Tiger-Lake-specific branch; an ADL-P validator must not inherit an omission
or assume those resources are disabled.

Required work before admission
------------------------------

A. Keep ADL-P display IP 13 separate from ADL-S display IP 12. Add ADL-S
   only when its PCI IDs and device-specific capabilities are enumerated.

B. Obtain the ADL-P display IP 13 register/programming specification:
   DBUF/DDB, DPT, pipe arbitration, watermarks, power wells, CDCLK, MBUS,
   and DDI/PHY, including platform stepping and errata.

C. Implement pure, separately named ADL-P policy helpers for DDB allocation,
   stride/format limits, DPT/GGTT address mode, power-domain dependencies,
   and pipe arbitration. Keep them independent of MMIO for boundary tests.

D. Add live register-snapshot validation only after register maps and field
   definitions are established. Read registers only after confirming the
   owning power well is enabled. Reject unknown plane, cursor,
   color-processing, compression, tiling, or address-mode states.

E. Keep CPU raster admission disabled until CPU aperture mapping attributes,
   DPT/GGTT coherency, page-table invalidation, and framebuffer lifetime
   rules are proven. CPU-only rendering removes GPU BLT submission; it does
   not remove display-fetch or memory-coherency requirements.

F. Test ADL-P/ADL-S classification, display-IP separation, DDB bounds, DPT
   addresses, stride boundaries, watermark coverage, plane/cursor rejection,
   and unknown platform/stepping values. Compile/run in Haiku and validate
   on physical Alder Lake hardware.

Corroborating source references
-------------------------------

* Linux i915 platform/display-version definitions:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_device.h
* Linux i915 DBUF/DDB and watermark implementation:
  https://code.googlesource.com/linux/torvalds/linux/+/23eb7901811a06805ec7d6e766dd82f083d03204/drivers/gpu/drm/i915/display/skl_watermark.c
* Intel/Linux Alder Lake-P workaround and PIPE_ARB programming:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display.c
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_wa.c
* Intel-authored DBUF tracker-state discussion, Bspec 49213:
  https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg352259.html
* Intel official public PRM catalog:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html

Current conclusion
------------------

The fail-closed behavior is correct. Haiku has a useful Gen12 universal
plane validator and an Alder Lake stride-boundary unit test, but neither is
an Alder Lake display implementation. The concrete blockers are the missing
public ADL display IP 13 specification, DPT addressing, ADL-specific
DBUF/DDB and watermark policy, power/clock topology, and pipe arbitration.
Do not enable Alder Lake CPU raster by changing the Tiger Lake group check
or reusing Tiger Lake constants.

New source-level findings (2026-12-18)
-------------------------------------

The public Intel Xe-LP API Developer and Optimization Guide (document ID
676369, updated 2023-03-31) explicitly lists Alder Lake among Xe-LP platforms.
It is an API/performance guide, not a display register programming manual.
Its existence must not be mistaken for an ADL-P Display IP 13 PRM:
https://www.intel.com/content/www/us/en/developer/articles/guide/lp-api-developer-optimization-guide.html

The following additional Linux i915 implementation details have now been
verified against upstream source snapshot
21eda3ea57c561749b61dfd15776c6da0dd9dc74. These are useful implementation
evidence and BSpec breadcrumbs, but remain secondary to Intel's actual
register specification and platform stepping errata.

9. DPT is configurable and has a specific setup path

Linux i915's intel_dpt_configure() has a Display Version 13 branch that
controls CHICKEN_MISC_2 / CHICKEN_MISC_DISABLE_DPT. DPT is controlled by
the driver's enable_dpt parameter; it is not an unconditional assumption
that every ADL-P scanout must use DPT. The Display Version 14 branch uses
per-plane PLANE_CHICKEN_DISABLE_DPT instead.

The i915 suspend/resume code also documents the mapping relationship:
framebuffers can be mapped to hardware through a GGTT-to-DPT page table.
DPT mappings must be suspended before GGTT mappings and rebuilt after GGTT
resume. This establishes that DPT is a translation layer over GGTT in this
implementation, not proof that a DPT address can be substituted directly
for Haiku's existing GGTT surface offset.

Source:
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/intel_dpt.c

Haiku consequence: first establish whether the intended ADL-P firmware/live
scanout uses DPT-enabled or DPT-disabled plane state. If DPT is enabled,
document the complete GGTT-to-DPT mapping, DPT base, PTE format, invalidation,
suspend/resume and mapping lifetime requirements before accepting a surface.
If DPT is disabled, validate the corresponding GGTT plane-address path
instead. Do not treat the mere presence of DPT capability as proof that
the current framebuffer address is DPT-translated.

10. ADL-P DBUF topology is explicitly different in upstream i915

The upstream skl_watermark.c source contains a separate adlp_allowed_dbufs[]
table and adlp_compute_dbuf_slices() dispatcher. The table distinguishes
joined-MBUS and unjoined-MBUS configurations. Among its entries:
- A single Pipe A or Pipe B may use all four DBUF slices when MBUS is joined.
- In unjoined mode, single Pipe A is assigned S1+S2 and single Pipe B
  S3+S4.
- A two-pipe A+B configuration assigns S1+S2 to A and S3+S4 to B.
- Other pipe combinations have explicit table entries; they are not safely
  inferred by scaling the Tiger Lake allocation.

The source comment says the table is based on BSpec for the platform.
Linux dispatches to adlp_compute_dbuf_slices() for display version >=13,
rather than tgl_compute_dbuf_slices() for version 12. This is strong
corroboration that the Tiger Lake two-slice profile is not reusable.

Source:
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/skl_watermark.c

A third-party Display 13 investigation reports BSpec 49255 and explains
that MBUS hashing distributes requests across slice pairs S0|S1 and S2|S3
in unjoined 2x2 mode, while joined 1x4 mode spans all four slices. It
describes a failure when only one member of a required pair is powered.
This is a useful lead, not an Intel-issued public specification; do not
copy its register values or patch without checking the applicable BSpec
and the exact ADL-P/RPL-P stepping:
https://github.com/b00t0x/WhateverXe/issues/297

11. More ADL-P workaround breadcrumbs

The same upstream i915 snapshot exposes these additional references:
- Wa_22011091694:adlp disables DPCE clock gating in GEN9_CLKGATE_DIS_5.
- BSpec/49189 is explicitly named as the ADL-P initialize sequence for
  DDI_CLOCK_REG_ACCESS in GEN8_CHICKEN_DCPR_1.
- Wa_22012358565:adl-p sets PIPE_ARB_USE_PROG_SLOTS in PIPE_ARB_CTL when
  enabling the pipe. The source's workaround predicate is keyed to display
  version 13, so Haiku must verify platform and stepping applicability
  rather than blindly treating the Linux predicate as an ADL-P-only rule.
- Wa_22010947358:adl-p changes MBUS DBOX A-credit values depending on
  whether MBUS is joined.
- ADL-P uses distinct MBUS DBOX B-credit values in pipe_mbus_dbox_ctl().

Sources:
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/intel_display_wa.c
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/intel_display.c
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/skl_watermark.c

12. Updated implementation decision

These sources narrow the unknowns but do not close them. Haiku can now
design pure, testable ADL-P policy code around the upstream DBUF table only
after its exact BSpec table and slice numbering are confirmed. The DPT
implementation must explicitly support both enabled and disabled states,
and must not assume DPT is always active. The workaround list needs a
platform/stepping applicability table and an audit of initialization order.

No ADL-P MMIO programming, DPT enablement, DBUF power changes, watermark
programming, or CPU-raster admission is authorized by these source findings
alone. The current fail-closed gate remains required.

13. Pure ADL-P DBUF slice policy helper

The ADL-P DBUF allocation table has now been transcribed into a pure
header-only helper, intel_adlp_dbuf_slice_mask(), with unit-test coverage
for all supported active-pipe combinations and both MBUS-join states.
Slice mask bits 0..3 represent the BSpec assignment labels S1..S4.
The upstream i915 code separately notes that DBUF_CTL register instances
use zero-based S0..S3 numbering; these policy masks must not be passed
straight through as register indices without an explicit translation.
enum dbuf_slice ordering.

The source of the table is upstream Linux i915
skl_watermark.c at commit
21eda3ea57c561749b61dfd15776c6da0dd9dc74. Its table comment explicitly
states that the ADL-P table is taken from BSpec 49255. The upstream
intel_display_power.h enum confirms DBUF_S1, S2, S3, S4 ordering:
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/skl_watermark.c
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/intel_display_power.h

The helper returns zero for unsupported pipe masks, invalid pipe indices,
and unsupported MBUS-join combinations. It has no MMIO side effects and
does not power DBUF slices, configure MBUS, allocate per-plane DDB ranges,
or calculate watermarks. It is policy-table coverage only.

The ADL-P table, expressed as active-pipe mask -> per-pipe DBUF slice mask,
is:

* A, joined: A=S1|S2|S3|S4
* B, joined: B=S1|S2|S3|S4
* A, unjoined: A=S1|S2
* B, unjoined: B=S3|S4
* A+B: A=S1|S2; B=S3|S4
* C: C=S3|S4
* A+C: A=S1|S2; C=S3|S4
* B+C: B=S3|S4; C=S3|S4
* A+B+C: A=S1|S2; B=S3|S4; C=S3|S4
* D: D=S1|S2
* A+D: A=S1|S2; D=S1|S2
* B+D: B=S3|S4; D=S1|S2
* A+B+D: A=S1|S2; B=S3|S4; D=S1|S2
* C+D: C=S3|S4; D=S1|S2
* A+C+D: A=S1|S2; C=S3|S4; D=S1|S2
* B+C+D: B=S3|S4; C=S3|S4; D=S1|S2
* A+B+C+D: A=S1|S2; B=S3|S4; C=S3|S4; D=S1|S2

Important: this is the upstream BSpec-derived allowed-slice policy table,
not a complete runtime allocation algorithm. In particular, overlapping
per-pipe masks in some configurations must be interpreted together with
the platform's DBUF overlap detection and DDB allocation rules. Do not
infer that two active pipes may independently consume the same slice
without the remaining hardware rules.

The helper and tests do not enable ADL-P. The Tiger Lake-only admission
gate remains unchanged. Before live use, still required are exact
Display 13 register semantics, DBUF power/overlap programming order,
MBUS joining and credit programming, DDB block allocation, watermark/SAGV
calculation, DPT/GGTT mode validation, and stepping-specific errata.


14. MBUS join selection is now a separate pure policy decision

Upstream i915 does not treat the MBUS join flag as an arbitrary caller choice.
adlp_check_mbus_joined() scans adlp_allowed_dbufs[] and returns the join flag
from the first row matching the active-pipe mask. The table intentionally puts
the two joined rows first: a lone Pipe A and a lone Pipe B. Every other listed
active-pipe topology selects unjoined MBUS. An unknown active-pipe mask falls
back to unjoined in Linux; Haiku's helper returns false for unknown masks,
which is fail-closed for the supported configurations.

Haiku now exposes intel_adlp_mbus_is_joined(activePipes) as a pure helper and
tests all 16 four-pipe masks plus an out-of-range mask. This lets callers
derive the join mode from topology rather than independently supplying a
potentially contradictory boolean to intel_adlp_dbuf_slice_mask().

This is still not a DBUF/MBUS programming implementation. Linux's DDB
allocator shows why the slice mask alone is insufficient: it derives a
contiguous DDB range from the slice set, computes the MBUS-relative offset,
groups pipes sharing a slice set, weights the shared range by horizontal
display width, and then checks overlaps using absolute offsets. Per-plane
DDB and cursor allocations and watermark constraints are subsequent steps.
Haiku must not convert the helper's overlapping slice masks directly into
register writes or infer a complete allocation from them.

References:
* Linux i915 ADL-P slice table and MBUS selection:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/stable/linux-stable/+/8f4e8687c8f9a3387f51cd534d80b383000d7776/drivers/gpu/drm/i915/display/skl_watermark.c
* The source's DDB range, MBUS offset, per-pipe weighting, and allocation
  logic are in the same file (skl_ddb_entry_for_slices(),
  mbus_ddb_offset(), intel_crtc_dbuf_weights(), skl_crtc_allocate_ddb()).

No ADL-P MMIO programming or CPU-raster admission is enabled by this helper.


15. ADL-P width-weighted DDB range validator

A pure helper now models the upstream i915 DDB range calculation without
assuming a real ADL-P DBUF capacity. The caller must provide the hardware-
derived total DBUF size, four-slice count, active-pipe mask, topology-derived
MBUS join mode, and each active pipe's horizontal display width.

For a slice mask, the helper computes the contiguous global DBUF interval from
the first through last assigned slice. It derives the MBUS-relative origin
from the lower S1/S2 or upper S3/S4 slice pair, then partitions the interval
among pipes with the exact same slice mask in ascending pipe order, weighted
by horizontal display width. The helper returns both MBUS-relative and global
end-exclusive ranges. A second helper computes every active pipe's range and
rejects zero-sized allocations and intersections in global DBUF coordinates.

This mirrors the core arithmetic in upstream i915:
* skl_ddb_entry_for_slices(): contiguous global range for a slice mask.
* mbus_ddb_offset(): S1/S2 or S3/S4 MBUS-relative origin.
* intel_crtc_dbuf_weights(): aggregate horizontal widths only for pipes with
  the same slice mask, accumulating prior pipes in pipe order.
* skl_crtc_allocate_ddb(): proportionally partition the range using integer
  arithmetic and restore the MBUS offset for absolute overlap checking.

Tests use synthetic 4096-block/four-slice geometry, explicitly not a claim
about ADL-P's actual DBUF size. They cover A+B, shared A+D, all 15 unjoined
active-pipe masks, joined A-only and B-only, invalid join topology, invalid
geometry, inactive pipe selection, and missing active-pipe width.

Important limitations:
* This is only the top-level per-pipe DDB range calculation. It does not
  calculate primary/overlay/cursor plane sub-allocations, watermarks, SAGV
  bandwidth, or required minimum DDB entries.
* It does not program DBUF_CTL, MBUS, slice power, or DDB registers.
* The 4-slice geometry is tied to the ADL-P policy table; the real slice size
  and total capacity still require authoritative platform-specific evidence.
* Integer partitioning that yields an empty interval is rejected rather than
  silently admitted.
* No Alder Lake-P scanout admission or CPU-raster gate is enabled.

References:
* Linux i915 current skl_watermark.c:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/973fd9493ec21f12e760fbbedeb7b0b2317c02f4/drivers/gpu/drm/i915/display/skl_watermark.c
* Linux i915 MBUS-relative DDB design discussion:
  https://www.mail-archive.com/intel-gfx%40lists.freedesktop.org/msg254170.html


16. Pure per-plane DDB partition policy

A second pure helper now models the per-pipe plane partition stage. It accepts
per-plane minimum DDB block requirements for each candidate watermark level,
relative data rates, a caller-computed fixed cursor reservation, and the
cursor's minimum requirement at each level. It chooses the highest level
whose cursor and plane minima fit, reserves the cursor at the end of the pipe
range, then distributes remaining blocks among planes in proportion to their
relative data rates using the same remaining-size/remaining-rate rounding
strategy as upstream i915.

This is deliberately a policy primitive, not an ADL-P watermark calculator.
The caller must provide correct minimums and cursor reservation from a
platform-qualified watermark calculation. No assumptions are made about
actual ADL-P DBUF capacity, cursor reservation, display latency, plane format,
or SAGV behavior. The input represents one DDB allocation per plane; this
does not create separate Y/UV allocations on Display 13.

Tests use synthetic ranges and minima. They cover highest-fitting-level
selection, fixed cursor tail reservation, contiguous plane ranges, minimum
preservation, cursor-driven level fallback, insufficient cursor reservation,
and invalid level count.

Upstream i915 corroboration:
* skl_cursor_allocation() derives cursor minimums from the same watermark
  calculation as a 256-pixel ARGB8888 linear cursor, then applies a floor of
  32 blocks for one active pipe or 8 blocks for multiple active pipes.
* skl_crtc_allocate_plane_ddb() reserves the cursor at the pipe DDB tail,
  finds the highest watermark level whose minimum plane/cursor blocks fit,
  and apportions remaining blocks by each plane's relative data rate.
* Display version 11 and later do not use the legacy separate NV12 Y-buffer
  DDB allocation path.

Source:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/e1c04510f521e853019afeca2a5991a5ef8d6a5b/drivers/gpu/drm/i915/display/skl_watermark.c

Outstanding before ADL-P use: obtain authoritative Display 13 definitions
and calculate per-plane watermark minima, cursor allocation, latency tables,
and bandwidth/SAGV eligibility. The public Intel documents reviewed so far do
not provide the complete Display 13 programming reference. This helper does
not relax the Alder Lake-P fail-closed scanout gate and performs no MMIO.


17. Display 13 watermark result arithmetic

Added a pure helper for the final watermark result stage, after the caller has
selected a latency-derived 16.16 result. It rounds selected blocks and lines
up, enforces at least one full line of blocks, preserves monotonicity against
the previous level, applies the Display 13 255-line limit, and calculates the
minimum DDB allocation. For linear planes,
the i915 Display 11+ rule adds ten-percent headroom (rounded up); for Y-tiled
planes, it accounts for scanline alignment and the extra tile lines. The
minimum allocation is made strictly greater than Result Blocks as required by
the BSpec rule cited in i915 (the final +1).

This is not a complete watermark calculator. It does not choose Method 1 vs
Method 2, derive plane blocks per line, calculate latency, program registers,
or determine SAGV eligibility. Its fixed-point and geometry inputs must come
from a separately qualified Display 13 path. In particular, the Display 13
latency tables and platform-specific workarounds remain unresolved; no
Tiger Lake latency values are reused for Alder Lake-P.

Linux i915 source used for arithmetic corroboration:
https://github.com/torvalds/linux/blob/21eda3ea57c561749b61dfd15776c6da0dd9dc74/drivers/gpu/drm/i915/display/skl_watermark.c
Relevant functions: skl_compute_plane_wm(), skl_wm_method1(),
skl_wm_method2(), skl_compute_wm_params(). The source distinguishes
DISPLAY_VER >= 13 for the 255-line field and DISPLAY_VER >= 11 for minimum
DDB allocation. This does not establish the exact ADL-P BSpec fields or
latency values.


20. Watermark Result Blocks correction and PCODE transport blocker

A deeper comparison with the complete upstream skl_compute_plane_wm() body
found one missing Display 13 term in intel_adlp_compute_wm_result(): i915
first rounds Selected Result Blocks up, then adds one to Result Blocks for
display versions below 30. The helper now applies that extra block before
the one-line floor and minimum-DDB calculation. The regression expectations
were updated accordingly. The minimum DDB requirement separately remains
max(min_ddb_alloc, Result Blocks) + 1, matching the source's explicit BSpec
strict-comparison comment.

The ADL-P latency path is now precisely bounded by upstream implementation
evidence:
* Display 13 is still on skl_read_wm_latency(); i915 switches to direct
  MTL_LATENCY registers only at Display 14.
* GEN9_PCODE_READ_MEM_LATENCY is mailbox command 0x6. Data0 selector 0
  returns latency levels 0..3; selector 1 returns levels 4..7. Four
  byte-sized latency fields are extracted from each response.
* i915's PCODE transport is not a simple uncoordinated MMIO write. Its
  implementation serializes access with a shared sideband lock, checks
  mailbox-ready state, writes DATA0/DATA1 and the command/ready bit, polls
  for completion with bounded timeouts, reads the response only after
  completion, and checks firmware error status. The specific watermark reader
  uses snb_pcode_read() directly; the separate parameterized
  snb_pcode_read_p() wrapper acquires a runtime-power reference, but that is
  not the path used by skl_read_wm_latency().
* The relevant mailbox register definitions and transport are in Linux
  intel_pcode_regs.h and intel_pcode.c. These are corroborating software
  references, not an Intel ADL-P Display PRM.

The GT mailbox transport is now moved behind three private device ioctls.
The kernel driver's device_ioctl() path owns the complete transaction and
holds the driver's global gLock mutex while issuing PCODE commands. The
Alder Lake-P command 0x6 reader performs both selector transactions under one
mutex acquisition, checks idle/completion and firmware status, and returns
the two raw response words to the accelerant for pure decoding. The Tiger
Lake display-voltage before/after requests are routed through the same kernel
mutex, rather than writing the shared mailbox registers directly from the
accelerant. This serializes all PCODE users implemented by this Intel Extreme
driver, including requests from accelerant clones.

This is stronger than the previous accelerant-local lock, but it is not a
system-wide sideband lock: firmware, the kernel GT power-management subsystem,
or another driver that accesses the mailbox without this driver's gLock can
still race the transaction. The kernel ioctl also does not acquire a verified
runtime-power reference. The reader remains disconnected from Display 13
scanout; external mailbox ownership, power-state requirements, ADL-P response
semantics, and hardware behavior still require validation. No watermark
register programming or scanout admission is enabled by this change.
References:
* Linux i915 PCODE transport (mailbox lock, readiness, bounded wait, status):
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/kdave/linux/+/58809f614e0e3f4e12b489bddf680bfeb31c0a20/drivers/gpu/drm/i915/intel_pcode.c
* Linux PCODE command and latency field definitions:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/will/linux/+/for-next/perf/include/drm/intel/intel_pcode_regs.h
* Linux i915 Display 13 latency acquisition and adjustment:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/stable/linux-stable/+/8f4e8687c8f9a3387f51cd534d80b383000d7776/drivers/gpu/drm/i915/display/skl_watermark.c

No PCODE MMIO access, ADL-P watermark programming, or scanout admission is
enabled by these changes.

19. Display 13 watermark method selection and input limits

The watermark review now includes a pure Display IP 13 method-selection helper.
It computes Method 1 from latency, pixel rate, bytes per pixel and DBUF block
size; computes Method 2 from latency, pixel rate, pipe horizontal total and
plane blocks per line; then applies the i915 selection rules: Y-tiled planes
use the greater of Method 2 and the Y-tile minimum, very narrow planes use
Method 2, latency at least as long as line time uses Method 2, and otherwise
uses Method 1. Display 10+ Method 1 includes the additional one-block term.

The helper takes all geometry and latency as caller inputs. It does not read
PCODE, infer ADL-P latency values, derive pixel rate/plane layout, or write
watermark registers. Tests use synthetic values and check both method branches,
Y-tile minimum selection, and invalid inputs.

The previous 128-scanline upper bound on y_min_scanlines was removed. That
limit was not established by the reviewed Display 13 source and was an
arbitrary rejection. Y-tile arithmetic now uses 64-bit extra-line calculations
and checks multiplication overflow instead. The actual Y-minimum scanline
value still must be derived from the selected format, cpp and rotation rules
for the hardware path.

Upstream i915 references:
* skl_wm_method1(), skl_wm_method2(), skl_compute_plane_wm():
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/stable/linux-stable/+/8f4e8687c8f9a3387f51cd534d80b383000d7776/drivers/gpu/drm/i915/display/skl_watermark.c
* The same source shows ADL-P-era Display 13 remains on the PCODE latency
  path (Display 14 switches to MTL latency registers). Its
  skl_read_wm_latency() reads two GEN9_PCODE_READ_MEM_LATENCY responses;
  this is not evidence that Haiku can safely issue those commands without
  a PCODE transport, serialization, timeout and error-recovery implementation.

No ADL-P hardware admission is enabled by this policy helper.

18. Watermark source audit and fixed-point correction

A follow-up source audit corrected the line calculation in
intel_adlp_compute_wm_result(). The operands are both unsigned 16.16 values,
so their fixed-point scales cancel when dividing selected result by blocks
per line. The implementation now uses ceil(selectedResult / blocksPerLine),
matching i915's div_round_up_fixed16(); it must not shift the numerator by 16
again. A fractional-result regression test covers this case.

The additional public PRM candidate found during research was checked by its
own title and front matter: IHD-OS-ACM-Vol 12-3.23 is explicitly for Intel
Arc A-Series and Data Center GPU Flex (Alchemist/Arctic Sound-M), not Alder
Lake-P. It therefore cannot be used as Display 13 authority. Intel's public
PRM catalog currently lists Rocket Lake and Tiger Lake families but no
Alder Lake-P family entry. Public third-party documentation indexes also
identify Alder Lake-P Display 13 as having no published display PRM; that is
corroboration only, not an Intel statement.

Sources:
* Intel PRM catalog: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html
* Alchemist/Arctic Sound-M PRM, Vol 12, title/front matter:
  https://www.x.org/docs/intel/ACM/intel-gfx-prm-osrc-acm-vol12-displayengine.pdf
* i915 fixed-point helper div_round_up_fixed16():
  https://git.ti.com/cgit/ti-linux-kernel/ti-linux-kernel-next/tree/drivers/gpu/drm/i915/i915_drv.h?id=494ad1e42d12e769881629cd5f26faf1cb0fd5a4
21. PCODE latency response decoding policy

The pure decoder is now used by the bounded PCODE reader after both mailbox
transactions return successfully. It extracts four byte-wide latency values from each of the two
GEN9_PCODE_READ_MEM_LATENCY responses, accepts only the hardware-selected
six- or eight-level count, clears unused levels, truncates all levels above
the first zero intermediate latency, applies the Display 12+ 3us memory-read
latency adjustment when level 0 is zero, and optionally applies the +1us
level-0 DIMM workaround. The workaround flag and number of levels are
explicit inputs to the pure decoder so the decoder can also serve other
Display generations. The ADL-P reader supplies the platform-derived six-level
count and disables the DIMM increment.

The decoder itself performs no MMIO and cannot validate the mailbox transport.
The reader aborts on either transaction timeout or nonzero firmware status;
partial responses are never passed to the decoder. The reader is not yet
connected to the Display 13 scanout path.

Tests cover byte extraction, six/eight-level output, zero-level truncation,
the 3us adjustment, optional level-0 increment, null output and invalid
level/adjustment arguments. Values are synthetic.

Upstream references:
* i915 latency adjustment and two-response extraction:
  https://git.zx2c4.com/wireguard-linux/tree/drivers/gpu/drm/i915/display/skl_watermark.c?id=b08494a8f7416e5f09907318c5460ad6f6e2a548
* PCODE command 0x6 and byte fields [7:0], [15:8], [23:16], [31:24]:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/will/linux/+/for-next/perf/include/drm/intel/intel_pcode_regs.h
* i915 mailbox lock, pre-existing-ready rejection, bounded completion poll
  (500us fast + 20ms slow for reads), and firmware status handling:
  https://codebrowser.dev/linux/linux/drivers/gpu/drm/i915/intel_pcode.c.html

22. Display 13 Y-tile watermark result correction

A line-by-line comparison of the Display 13 watermark result path found that
the Y-tile extra-scanline calculation contributes to minimum DDB allocation,
not to Result Blocks. The earlier helper incorrectly raised Result Blocks to
the tile-expanded allocation. That is now corrected: Result Blocks is
ceil(Selected Result) + 1, floored to at least one line; the Y-tile-expanded
line count is used only to compute the Y-tile minimum DDB allocation. The
Display 13 helper no longer applies the Gen9-only previous-level monotonic
adjustment. These changes match the current i915 Display IP 13 implementation.

The PCODE decoder regression expectation was corrected too: when level 0 is
zero, the 3us read-latency adjustment applies to every valid level; the optional
+1us level-0 DIMM workaround is applied afterwards, making level 0 4us.

Reference:
https://git.zx2c4.com/wireguard-linux/tree/drivers/gpu/drm/i915/display/skl_watermark.c?id=b08494a8f7416e5f09907318c5460ad6f6e2a548

24. Derivation of ADL-P latency level count and DIMM adjustment

Upstream i915 defines HAS_HW_SAGV_WM as Display Version >=13 on integrated
platforms. Alder Lake-P is Display Version 13 and integrated, so its watermark
level count is six rather than eight. The reader now fixes this count instead
of asking the caller to guess. i915's Gen12 DRAM-info path leaves the 16Gb-DIMM
flag false (the allocated DRAM-info structure is zero-initialized and the
Gen12 path reads global memory info without setting that flag), so the ADL-P
reader does not apply the +1us level-zero increment. The generic pure decoder
still supports six or eight levels and an explicit DIMM-adjust flag for reuse
by other generations.

References:
* HAS_HW_SAGV_WM definition:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/intel_display_device.h
* Gen12 DRAM-info selection and zero-initialized state:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/refs/heads/master/drivers/gpu/drm/i915/display/intel_dram.c
* i915 watermark level count selection:
  https://git.zx2c4.com/wireguard-linux/tree/drivers/gpu/drm/i915/display/skl_watermark.c?id=b08494a8f7416e5f09907318c5460ad6f6e2a548

23. Bounded ADL-P PCODE mailbox reader

A callable intel_adlp_read_wm_latencies() path is now present in Pipes.cpp.
It is restricted to INTEL_GROUP_ALD and fixes the latency count at six. This
matches HAS_HW_SAGV_WM for integrated Display 13. It issues PCODE command 0x6
twice with Data0 selectors 0 and 1, checks busy/ready state and the low-byte
firmware status, and returns decoded values only when both transactions
succeed. The 16Gb-DIMM level-zero increment is disabled, matching i915's
Gen12 DRAM-info path (the zero-initialized has_16gb_dimms field remains false). The command and the existing display
voltage request share the GT mailbox registers. Callers must hold the shared
accelerant lock; this is currently a contract rather than an internal lock
acquisition, because the mode-set path already holds that lock. The wait is
bounded and yields after its initial 500us polling period.

The reader is deliberately not invoked during normal initialization or
scanout: the ADL-P path is still not admitted and the mailbox reader has not been
tested on hardware. At this stage the accelerant calls the kernel-owned ioctl;
the driver's global gLock serializes Intel Extreme ioctl callers across clones,
but it is not a system-wide sideband lock and cannot exclude firmware or
unrelated kernel GT clients. No proven GT runtime-power reference is acquired
by this path. The remaining work is to validate those platform assumptions,
derive the actual plane/cursor/SAGV inputs, integrate latency acquisition into
a complete modeset and watermark calculation, and exercise it on Alder Lake-P
hardware.

26. Kernel-owned PCODE transaction serialization

The accelerant no longer writes the GT mailbox registers directly for the
ADL-P watermark latency read or Tiger Lake display-voltage requests. Three
private ioctl operations carry these requests into the Intel Extreme kernel
device driver. The kernel validates the request magic and buffer length, then
holds the driver's global gLock while it performs the complete operation.
The two PCODE latency selectors are kept in one critical section, preventing
another Intel Extreme accelerant clone from interleaving a voltage command
between selector 0 and selector 1. The DPLL voltage requests use the same
kernel serialization point.

The mutex is driver-local, not system-wide. It cannot serialize firmware or
other kernel clients that access PCODE outside this driver, and the ioctl path
has not acquired a proven GT runtime-power reference. The latency read remains
unwired to scanout. This is an architectural improvement to in-driver
serialization, not proof that the PCODE path is safe to enable. Build and
hardware validation remain outstanding.

25. Six-level PCODE decoder output bound

A memory-safety audit found that the generic latency decoder always wrote eight
entries even when called with the ADL-P six-level configuration. The ADL-P
reader's public output contract does not require an eight-element destination,
so a six-entry caller buffer could be overwritten by the two unused high
latency fields. The decoder now writes exactly numLevels entries; six-level
calls consume only the first two bytes of the second response, while eight-level
calls consume all four. The regression test places canaries immediately after
a six-entry destination and checks that both remain unchanged.

This is a source-level fix and regression test addition. The test has not yet
been compiled or executed in a Haiku build.

27. Kernel-owned PCODE ioctl contract

The new ioctl request structure carries a magic value, a voltage level, and
two response words. The kernel validates the structure size and magic before
issuing any command. The latency operation copies the response words back only
on complete success; voltage operations do not copy back unused request data.
The accelerant performs the Display 13 six-level/3us latency decoding only
after the kernel transaction succeeds.


28. ADL-P DDB register encoding primitive

The per-pipe DDB allocator returns MBUS-relative, end-exclusive ranges.
Added a pure Display 13 PLANE_BUF_CFG encoder for the 12-bit start and
12-bit inclusive-end fields. Empty allocations encode as zero; non-empty
ranges reject inverted/empty bounds and values outside the 12-bit hardware
field. Regression coverage includes a 160-block range, the one-block range
at the top of the field, empty allocations, and invalid ranges.

This is only the register-format boundary. It does not program the register,
establish the correct live pipe topology, derive plane/cursor minima, or
prove that a proposed allocation is safe while old scanout is active.

The ADL-P sequence remains different from Tiger Lake: upstream i915 explicitly
avoids DBUF/MBUS setup during display initialization and performs it as part of
modesetting because allocation depends on the pipes left enabled. No Tiger
Lake power-up sequence is reused for ADL-P. The hardware programming path
remains disabled until Intel's ADL-P register sequencing and safe transition
requirements are fully established.

References:
* Upstream i915 ADL-P DBUF/MBUS modeset-only change (BSpec 49213):
  https://repo.or.cz/drm/drm-tip.git/log/51317434e19788e1c6acce9e108c3da77c4be1f5
* Upstream i915 DDB register writer and end-exclusive to inclusive conversion:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/mricon/linux/+/refs/heads/b4/docs-pgp-guide/drivers/gpu/drm/i915/intel_pm.c
* ADL-P DBUF allocation table (BSpec 49255):
  https://git.zx2c4.com/wireguard-linux/tree/drivers/gpu/drm/i915/display/skl_watermark.c?id=b08494a8f7416e5f09907318c5460ad6f6e2a548

29. Display 13 cursor and hardware SAGV watermark primitives

Added pure helpers for two missing inputs to ADL-P's six-level watermark/DDB
calculation:

* Cursor DDB reservation applies i915's minimum floor: 32 blocks for one
  active pipe, 8 blocks for multiple active pipes, or a larger caller-derived
  cursor watermark minimum. The cursor's actual watermark minimum must be
  computed with the normal watermark algorithm using platform cursor
  dimensions and ARGB8888 linear format; this helper does not invent it.
* ADL-P has hardware SAGV watermark registers. SAGV WM0 latency is level-zero
  memory latency plus the PCODE SAGV block time. Missing/zero block time or
  invalid base latency fails closed.
* Optional transition watermark calculation uses the Display 11+ offset
  (4 minimum + 10 configurable) only when the caller has independently
  established that transition watermarks/IPC are enabled. Otherwise the
  transition result remains disabled.

This follows i915 cursor allocation, tgl_compute_sagv_wm(),
skl_compute_transition_wm(), and Display 13 HAS_HW_SAGV_WM behavior. For
ADL-P, i915 reads SAGV block time with GEN12_PCODE_READ_SAGV_BLOCK_TIME_US;
this branch does not yet have a validated PCODE command path for that value.
The helper accepts block time as an explicit input and does not enable SAGV
or program SAGV WM registers. The timeout follows i915's generic PCODE read
budget (500 us fast wait plus 20 ms slow wait), not the 100 us timeout in the
DG1 Display PRM; that PRM is not ADL-P authority.

The cursor math now covers per-level WM minima and the fixed/tail DDB
reservation policy. Still outstanding are verified platform cursor dimensions
and rates, integration into the live ADL-P modeset allocator, and CUR_BUF_CFG
register programming. The full
SAGV pipeline remains incomplete: read and validate block time, calculate
SAGV WM0 and transition WM for every enabled plane including cursor, check
vblank constraints, program dedicated SAGV registers, and sequence SAGV
control safely. Hardware scanout remains disabled.

References:
* i915 cursor allocation and fixed cursor DDB reservation:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/aaed66fadba2d2de8fe0daa0aa3eac827d2076b9/drivers/gpu/drm/i915/display/skl_watermark.c
* i915 SAGV block-time acquisition and requirements:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/aaed66fadba2d2de8fe0daa0aa3eac827d2076b9/drivers/gpu/drm/i915/display/skl_watermark.c
* i915 hardware SAGV WM and transition calculations:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/aaed66fadba2d2de8fe0daa0aa3eac827d2076b9/drivers/gpu/drm/i915/display/skl_watermark.c

30. ADL-P SAGV block-time acquisition

Added a kernel-owned PCODE ioctl for GEN12_PCODE_READ_SAGV_BLOCK_TIME_US
(mailbox command 0x23). The kernel serializes the command with the existing
PCODE mailbox transactions, writes zero to Data0/Data1, uses a bounded 20.5 ms completion budget, checks the firmware status byte, and returns a
nonzero microsecond value to the accelerant. The accelerant wrapper exposes
the value to the pure SAGV watermark calculation. A zero, implausibly large,
or failed response is rejected rather than enabling SAGV with an assumed
latency.

This follows the upstream i915 Display 12+ block-time reader. It does not
establish global exclusion against firmware or unrelated kernel clients,
GT power-state/forcewake requirements, or hardware correctness. No SAGV
control write or watermark register programming is performed.

References:
* i915 Display 12+ SAGV block-time PCODE read:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/aaed66fadba2d2de8fe0daa0aa3eac827d2076b9/drivers/gpu/drm/i915/display/skl_watermark.c
* DG1 PRM command 0x23 description (its DG1-specific 100 us timeout is not reused for ADL-P):
  https://kiwitree.net/~lina/intel-gfx-docs/prm/dg1/intel-gfx-prm-osrc-dg1-vol12-displayengine.pdf


## 31. SAGV WM0 and transition DDB admission

The regular per-plane allocator establishes the final DDB ranges and the
cursor receives its separate tail reservation. Display 13 SAGV WM0 and SAGV
transition watermarks are then checked against those actual allocations for
every active plane, including the cursor. This follows i915's post-allocation
checks: WM0 and transition minima are tested independently against each
plane's DDB range.

The new pure helper
`intel_adlp_sagv_ddb_allocations_are_valid()` reports SAGV eligibility only
when every active plane and the cursor can satisfy its SAGV WM0 minimum.
Transition WM remains optional: it is admitted only when all active planes
and the cursor have a nonzero transition minimum that fits. A transition
failure does not by itself disable SAGV; a WM0 failure does.

Regression cases cover successful admission, an oversized transition
minimum, an oversized SAGV WM0 minimum, a cursor shortage, and invalid empty
input. The helper is not yet called by a live ADL-P modeset path. No SAGV
register writes, IPC enablement, or SAGV control requests are performed.
ADL-P scanout therefore remains fail-closed pending register authority,
power/MBUS/DBUF sequencing, and complete live modeset integration.

Reference: upstream i915 `skl_crtc_allocate_plane_ddb()` and
`skl_check_wm_level()` in
`drivers/gpu/drm/i915/display/skl_watermark.c` (Display 12/13 path).


## 32. ADL-P MBUS DBOX credit policy

Added the pure helper `intel_adlp_mbus_dbox_control_value()` for the
Display 13 per-pipe DBOX control value. It accepts only active A/B pipe
topologies and emits the Display 12+ back-to-back transaction controls
(MAX=16, DELAY=1, regulation enabled), bandwidth credit 2, B-credit 8,
and ADL-P A-credit 4 (unjoined) or 6 (joined).

The A-credit choice is the ADL-P-specific
`Wa_22010947358` documented in upstream i915. This is intentionally not
the generic Tiger Lake B-credit 12 profile. The helper uses the upstream
register field positions: B2B MAX [24:20], DELAY [19:17], regulation [16],
BW [15:14], B [12:8], and A [3:0].

Tests cover single-pipe A and B joined configurations, dual-pipe unjoined
configuration, and invalid pipe masks. This is an encoding helper only:
there is no MMIO write, no MBUS_CTL join transition, and no DBUF slice power
sequencing. i915 performs joined-MBUS transitions in ordered pre/post DDB
phases; this driver must not copy those writes until the required DBUF/pipe
quiesce and rollback behavior is established from Intel platform authority.


The follow-up helper `intel_adlp_mbus_join_control_value()` encodes the
MBUS_CTL join/hash/pipe-select fields for supported A/B topologies. The
pipe-select value is an explicit input because it depends on the transition:
i915 selects the joined pipe only when that pipe is not being modeset, and
uses JOIN_PIPE_SELECT_NONE otherwise. Joined single-pipe state uses 1x4
hashing and JOIN; unjoined state uses 2x2 hashing. Both joined and unjoined
states can carry a selected pipe or NONE when the topology permits it.
Regression coverage checks each field combination and rejects a selected
pipe that is not active. It is a value encoder only and is not wired to
hardware writes. Upstream i915 performs joined-MBUS changes in ordered
pre-DDB and post-DDB phases; a direct one-shot write would not reproduce
that transition protocol.


## 33. Ordered DBUF slice transition planning

Added `intel_adlp_compute_dbuf_transition()` as a pure two-phase planner.
For an old and new required-slice mask, it computes the union that must be
powered before the DDB change, the final mask after the change, the slices
that must be enabled before DDB programming, and the slices that may be
disabled only after DDB programming. This matches i915's
`intel_dbuf_pre_plane_update()` and `intel_dbuf_post_plane_update()`
ordering.

The masks are zero-based Display 13 DBUF slice IDs S0..S3. The DBUF_CTL
register offsets retain the historical address ordering: indices 0..3 map
to 0x45008, 0x44fe8, 0x44300, and 0x44304. The new
`intel_adlp_dbuf_ctl_register_offset()` helper makes that translation
explicit; callers must still issue the power request and verify state. The planner does not touch
MMIO. The hardware path must issue DBUF_POWER_REQUEST, perform the posting
read/delay, and verify DBUF_POWER_STATE before proceeding. Upstream i915's
slice power helper performs a fixed 10 us delay and then checks the
power-state bit; the Haiku path still needs an ADL-P-qualified wait/timeout
and failure rollback strategy.

Keep the two DBUF tracker fields separate. BSpec 49213 says the
initialization field DBUF_TRACKER_STATE_SERVICE (bits 23:19) should be
rewritten to 0x8 only on Display 12 and DG2; Display 13 and other platforms
should retain their hardware default. This is not the same field as the
ADL-P runtime DBUF_MIN_TRACKER_STATE_SERVICE (bits 18:16), which i915 updates
when the MDCLK:CDCLK ratio or MBUS-join state changes. No live slice power
or DDB programming is enabled by this planner.


## 34. ADL-P runtime DBUF minimum tracker service

Added the pure helper `intel_adlp_min_tracker_state_service_value()` for
the ADL-P runtime `DBUF_MIN_TRACKER_STATE_SERVICE` field. The field occupies
bits [18:16] of DBUF_CTL_S. Upstream i915 explicitly programs field value 3
when MBUS is joined and 1 when it is unjoined. These are field values, not
the initialization `DBUF_TRACKER_STATE_SERVICE` value and not an assumed
ratio-minus-one formula. The helper encodes only the documented ADL-P
joined/unjoined values and does not program DBUF_CTL.

This is distinct from `DBUF_TRACKER_STATE_SERVICE` in bits [23:19].
BSpec 49213 says initialization should rewrite that field to 0x8 only on
Display 12 and DG2; Display 13 should preserve its hardware default. The
runtime minimum-tracker field remains an explicit modeset-time update.
Do not conflate the two fields or use the initialization exception to skip
the runtime ratio update.

For ADL-P (Display 13), upstream i915's ratio policy is fixed: an
unjoined MBUS uses tracker value 1 and a joined MBUS uses value 3. The
MDCLK:CDCLK ratio derivation introduced for Display 20 must not be projected
back onto ADL-P. Thus no runtime clock-ratio measurement is needed to select
the ADL-P 1/3 values. What remains unimplemented here is the safe live
transition: old/new atomic-state integration, DBUF-slice power ownership,
per-slice MMIO read-modify-write, required synchronization, and rollback.
ADL-P scanout remains disabled.

References:
* BSpec 49213 tracker initialization rule, Intel-authored i915 patch:
  https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg352892.html
* i915 runtime ratio update and joined-MBUS doubling:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/%2B/973fd9493ec21f12e760fbbedeb7b0b2317c02f4/drivers/gpu/drm/i915/display/skl_watermark.c
* i915 MDCLK:CDCLK ratio derivation (fixed ratio 1 before Display 20):
  https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg324296.html
* i915 DBUF_CTL field definitions: DBUF_TRACKER_STATE_SERVICE [23:19],
  DBUF_MIN_TRACKER_STATE_SERVICE [18:16], DBUF_POWER_REQUEST bit 31,
  DBUF_POWER_STATE bit 30:
  https://gbmc.googlesource.com/linux/%2B/5e049663f678938dd56812ba870a471060f8ce28/drivers/gpu/drm/i915/i915_reg.h


## 35. ADL-P MBUS/DBUF sequencing: verified software ordering, hardware gates

The MBUS/DBUF sequence must be treated as a state transition coupled to
DDB and plane updates, not as independent register writes. The reviewed
upstream i915 implementation and Intel-authored BSpec discussion establish
the following ordering model:

1. Compute the complete new display state before touching hardware:
   active pipe mask, joined-MBUS state, per-slice DDB allocation, plane and
   cursor watermarks, DBUF slice mask, and DBOX credit values. Reject the
   transition if any allocation or watermark does not fit.
2. Power on every DBUF slice in old|new before moving any DDB allocation.
   For each slice, set DBUF_POWER_REQUEST and verify DBUF_POWER_STATE.
   Never power down an old slice while any old DDB allocation can still
   reference it.
3. For a transition from multiple active pipes to a joined single-pipe
   topology, program the pre-DDB MBUS join state, the per-slice minimum
   tracker service value (3 for joined, 1 for unjoined), and DBOX credits
   in the pre-plane phase, with the required active-pipe synchronization
   selection. Keep the old/new slice union powered.
4. Reprogram DDB allocations and the associated plane/cursor watermarks
   while the required old and new DBUF slices are powered. Plane and
   surface programming must obey the relevant pipe/plane enable sequencing.
5. For a transition from joined single-pipe to multiple active pipes,
   perform the MBUS unjoin and DBOX credit changes after DDB reallocation
   but before enabling the additional CRTC/pipe. When this is a fastset
   rather than a full modeset, wait for the required vblank on the still
   active synchronization pipe before enabling the additional display.
6. For a transition from joined to unjoined during a non-modeset update,
   update the runtime minimum tracker service and DBOX state, change MBUS
   hashing/join state with the selected synchronization pipe, and wait for
   the required next vblank. DBOX credit changes also require a vblank
   wait when the affected CRTC was already active and no full modeset is
   being performed.
7. Only after DDB and plane state no longer reference obsolete slices may
   the post-plane phase power down old\new slices. Check every power-state
   transition and abort/fail closed on mismatch.

The pipe selector is not always NONE. The vblank-synchronized i915 sequence
selects the active pipe when that pipe remains active without a modeset;
otherwise it uses JOIN_PIPE_SELECT_NONE. A single-pipe topology is required
for joined mode. The exact pipe and wait decision must come from the old/new
atomic state, not just the new active-pipe mask.

The upstream implementation explicitly notes that MBUS joining must be
vblank synchronized and coordinated with DBUF reprogramming. Its sequence
places joined-MBUS enable before the DDB transition and unjoin after DDB
reallocation but before enabling more displays. The upstream patch history
also records the additional vblank wait requirements for unjoining and DBOX
credit changes. These ordering rules are corroboration, not a substitute
for the Alder Lake-P BSpec.

Hardware authority remains incomplete. The public Intel Tiger Lake Display
Engine PRM documents DBUF request/state sequencing and a 10 us timeout, but
Tiger Lake is Display 12 and is not sufficient authority to copy power
well, slice, or timing details to Alder Lake-P Display 13. The reviewed
public Intel Alder Lake-P documentation landing page did not expose an
ADL-P Display Engine PRM or the relevant BSpec pages. The DBUF_CTL address
to Display 13 slice-name translation is separately resolved at source level:
the Display 13 naming uses zero-based S0..S3 while the physical offsets
remain 0x45008, 0x44fe8, 0x44300, and 0x44304. The remaining
hardware-authority gaps are ADL-P DBUF power request timeout/settle
behavior, DBOX vblank behavior, MBUS transition timing, and
rollback/recovery rules.

No live ADL-P MMIO sequence is enabled. Do not relax scanout admission
until the ADL-P PRM/BSpec pages or an equivalent Intel-authorized hardware
reference verify every register field, power dependency, ordering rule,
timeout, and error-recovery requirement, followed by build/test and
physical-hardware validation.

References:
* i915 vblank-synchronized MBUS transition patch, including pre/post DDB
  ordering, pipe selection, DBOX updates, and vblank waits:
  https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg335321.html
* i915 follow-up MBUS transition implementation:
  https://www.mail-archive.com/intel-gfx@lists.freedesktop.org/msg336906.html
* i915 DBUF_CTL register field definitions:
  https://code.googlesource.com/linux/torvalds/linux/+/4df22ca85d3d73f9822b1a354bb56dd1872180cd/drivers/gpu/drm/i915/i915_reg.h
* Intel Tiger Lake Display Engine PRM, used only as a comparison and
  explicitly not treated as Alder Lake-P authority:
  https://cdrdv2-public.intel.com/705833/intel-gfx-prm-osrc-tgl-vol-12-display-engine.pdf
* Intel Alder Lake-P public documentation landing page:
  https://www.intel.com/content/www/us/en/products/platforms/details/alder-lake-p/docs.html


## 36. Display 13 DBUF_CTL slice naming and offset translation

The upstream i915 register header explicitly states that DBUF_CTL instances
were named S1..S4 on Display 11/12, while Display 13 BSpec changes the names
to zero-based S0..S3. The MMIO addresses do not move: Display 13 slice index
0 maps to 0x45008, index 1 to 0x44fe8, index 2 to 0x44300, and index 3 to
0x44304. Therefore the old S1..S4 names are historical aliases for the
same physical register order, not the Display 13 logical identifiers.

Added `intel_adlp_dbuf_ctl_register_offset()` to make this address mapping
explicit and boundary-tested. The ADL-P allocation masks now document their
bits as zero-based Display 13 slice IDs. This resolves the naming/offset
translation question at source level; it does not establish ADL-P DBUF
power timing, the supported-slice fuse mask, or a safe live power sequence.
No MMIO programming is enabled.

Reference: upstream i915 `i915_reg.h`, DBUF_CTL definitions and the
Display 13 numbering note:
https://gbmc.googlesource.com/linux/%2B/9a5523f72bd2b0d66eef3d58810c6eb7b5ffc143/drivers/gpu/drm/i915/i915_reg.h


## 37. DBUF power request/state handoff hazard

A DBUF power-state bit alone is not a safe indication that the driver owns an active power request. QEMU's VFIO Intel-GPU quirk documents a firmware handoff case in which DBUF_CTL reads POWER_STATE=1 while POWER_REQUEST=0. A guest driver that trusts the stale state bit and skips asserting POWER_REQUEST can then lose DBUF power, causing plane FIFO underruns and corrupted scanout.

For any future Haiku DBUF power path, use the request bit as well as the state bit: explicitly assert or clear POWER_REQUEST for the requested target state, perform the required posting read, and then poll POWER_STATE with a bounded, platform-qualified timeout. Do not adopt a shortcut that infers a live, owned request from POWER_STATE alone. Treat unexpected request/state combinations as a transition failure and keep scanout disabled or quiesce it safely; do not proceed to DDB changes based on a stale state observation.

This QEMU source is independent corroboration of a firmware/virtualization handoff hazard, not an Intel ADL-P programming specification. It does not establish the ADL-P timeout, settle delay, or rollback sequence, which remain open blockers.

Reference: QEMU `hw/vfio/igd.c`, DBUF_CTL sanitize quirk:
https://github.com/qemu/qemu/blob/master/hw/vfio/igd.c


## 38. ADL-P DBUF slice capability mask

The ADL-P allocation table addresses four DBUF slices. Upstream i915's ADL-P-specific allocation table uses all four slice identifiers for single-pipe joined-MBUS operation and partitions them into two-slice pairs for the supported unjoined topologies. QEMU's VFIO IGD quirk independently documents that ADL-P exposes four DBUF_CTL slices, while distinguishing it from Tiger Lake, Rocket Lake, and Alder Lake-S, which expose two. This confirms the ADL-P platform capability mask as 0x0f (four slices).

Added `intel_adlp_supported_dbuf_slice_mask()` returning 0x0f and tests that feed this mask into the transition planner, verify the union/final masks, and reject a slice outside the platform mask. This is a platform capability constant, not a runtime fuse-register read or proof that every board/SKU has no disabled slice. If Intel documentation or hardware reports a narrower per-device mask, the runtime value must narrow this constant before planning; unknown bits remain rejected.

References:
* Upstream i915 ADL-P allocation table and platform-specific slice assignment:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/mricon/linux/+/refs/heads/b4/docs-pgp-guide/drivers/gpu/drm/i915/intel_pm.c
* QEMU VFIO IGD DBUF slice-count notes distinguishing ADL-P from TGL/RKL/ADL-S:
  https://github.com/qemu/qemu/blob/master/hw/vfio/igd.c


## 39. DBUF request/state handshake validation

The DBUF power handshake must distinguish the software request bit (POWER_REQUEST, bit 31) from hardware status (POWER_STATE, bit 30). Upstream i915 updates POWER_REQUEST with a read-modify-write, performs a posting read, waits 10 microseconds, and checks POWER_STATE. QEMU documents a firmware handoff hazard where POWER_STATE can remain set while POWER_REQUEST is clear; relying on STATE alone can skip re-requesting power and lead to FIFO underrun and corrupted scanout.

Added pure helpers to encode the request-bit change while preserving other DBUF_CTL fields and to accept a completed transition only when REQUEST and STATE both match the target. Regression tests cover enabled, disabled, stale-state, missing-state, and request-only combinations. These helpers do not perform MMIO, posting reads, delays, polling, or recovery. The i915 10-microsecond delay is corroborating implementation evidence, not Intel ADL-P PRM authority; do not treat it as a validated Haiku timeout until confirmed against the platform PRM and tested on the target hardware.

References:
* i915 DBUF request/posting-read/delay/state check:
  https://code.googlesource.com/linux/torvalds/linux/+/9f7853d7609d59172eecfc5e7ccf503bc1b690bd/drivers/gpu/drm/i915/display/intel_display_power.c
* QEMU firmware handoff stale-state quirk:
  https://github.com/qemu/qemu/blob/master/hw/vfio/igd.c


## 40. DBUF power-transition failure recovery policy

Added the pure helper `intel_adlp_compute_dbuf_recovery()` to make the
failure boundary explicit for the two DBUF power phases.

* If a newly required slice fails to power on, DDB has not yet changed.
  Recovery re-requests the old slice mask, retains the old DDB allocation,
  and forbids proceeding to DDB programming. The existing allocation is
  not replaced with a partially powered topology.
* If an obsolete slice fails to power down after DDB has moved, recovery
  re-requests the new allocation mask plus the failed-to-disable slices.
  The new DDB allocation remains authoritative; excess powered DBUF is
  retained rather than risking shutdown of a slice with uncertain state.

The helper rejects failures outside the relevant transition delta, mixed
pre- and post-DDB failure reports, unsupported masks, and empty failure
reports. Tests cover both recovery directions and invalid inputs.

This is deliberately a policy planner, not a hardware transaction engine.
The caller must still serialize transitions, perform MMIO read-modify-write
and posting reads, poll request/state with an ADL-P-qualified timeout, and
verify rollback or retained-power state. If an enable rollback itself cannot
be verified, the caller must keep scanout fail-closed and must not attempt
DDB reallocation. If a post-DDB power-down fails, it must leave the affected
slice requested and powered until a later safe retry. No live ADL-P register
programming or scanout admission is enabled by this change.


## 41. ADL-P DBUF timeout authority and polling policy

The public Intel PRM search performed for this review found a Tiger Lake
Display Engine Volume 12 document, but did not find an Alder Lake-P
(Display IP 13) Display Engine PRM. The public PRM index reviewed for this
work likewise lists no published ADL-P Display Volume 12. This is a
documentation-availability finding, not proof that no confidential or
customer-only BSpec material exists.

The Tiger Lake Display 12 PRM initialization and un-initialization sequences
specify polling DBUF_POWER_STATE after setting or clearing DBUF_POWER_REQUEST,
with a 10 us timeout. That is authoritative for the Tiger Lake document's
platform scope only. It must not be copied into ADL-P Display 13 as a
platform-qualified timeout without an ADL-P BSpec/PRM source or direct
hardware qualification.

The reviewed i915 implementation is corroborating implementation evidence,
not the Intel hardware specification. Its helper performs a request
read-modify-write, a posting read, a fixed 10 us delay, and one state read;
it does not implement a repeated state-poll loop in that helper. It logs a
warning on mismatch and the caller updates its software enabled-slice mask
after iterating the slices. Haiku must not copy the software-state update on
a failed transition: the recovery planner added in section 40 requires the
caller to retain the old state on pre-DDB failure and retain the new DDB
state plus powered slices on post-DDB shutdown failure.

Implementation decision:

* Do not encode 10 us as an ADL-P timeout constant.
* Keep timeout duration an explicit parameter of any future hardware
  transition routine until an ADL-P authority or hardware measurement
  establishes its value.
* Use a bounded monotonic-time polling loop, with a posting read after the
  request write, and verify both request readback and POWER_STATE where the
  register semantics permit. The poll interval and timeout remain
  unqualified; they must be sourced or measured before enabling the path.
* Serialize the complete slice-mask transition and software-state commit
  under one display power/transition lock. Do not publish the new software
  mask until every required slice has reached the requested state.
* On timeout, return an error to the caller and run the phase-specific
  recovery in section 40. If recovery cannot be verified, keep scanout
  disabled and preserve resources rather than proceeding with an uncertain
  DDB/DBUF configuration.

Sources reviewed: Intel Tiger Lake Display Engine PRM, Volume 12,
Revision 1.0, initialization and un-initialization sequences; Linux i915
`gen9_dbuf_slice_set()` and `gen9_dbuf_slices_update()`; public Intel PRM
index. The Tiger Lake PRM and i915 source are cited here only for the
specific distinctions above, not as ADL-P timing authority.


## 42. Accelerant lock ownership audit for a future DBUF transaction

Reviewed the shared accelerant state and the current lock users before
introducing a DBUF MMIO transaction.

The shared structure currently exposes two locks:

* `accelerant_lock` is acquired by modeset and viewport paths in
  `mode.cpp`. It is the existing candidate for serialization with
  modesets, but its complete lock-order relationship with port, pipe,
  DPMS, and power-management callbacks must be audited before a DBUF
  routine acquires it internally.
* `engine_lock` is acquired by the synchronous CPU 2D engine hooks in
  `engine.cpp`. It protects framebuffer/render access and must not be
  repurposed as the display-power lock. Doing so would conflate engine
  ownership with display modeset serialization and could create lock-order
  inversions.

The register accessors in `accelerant.h` are direct volatile MMIO loads
and stores. They do not provide transaction serialization, posted-write
completion, timeout handling, or rollback. The Tiger Lake DBUF routine in
`Pipes.cpp` is explicitly gated to `INTEL_GROUP_TGL`; its 10 us polling
loop is backed by the Tiger Lake Display 12 PRM and must remain separate
from any Alder Lake-P Display 13 implementation.

The current source does not yet contain an ADL-P DBUF transaction entry
point, a published software DBUF slice-state field, or a dedicated
display-power lock. The existing `accelerant_lock` may be the correct
serialization boundary, but this audit does not establish that it can be
taken safely from every prospective caller or that it covers every clone
and DPMS path. A lock-order/call-graph audit is required before adding a
new lock acquisition or mutating shared state.

Implementation decision:

* Do not add a speculative lock or take `engine_lock` around DBUF MMIO.
* Keep the ADL-P transaction disabled and its current fail-closed scanout
  gate intact.
* Before implementing the hardware transaction, map every modeset,
  DPMS, pipe-enable, cursor, and DBUF caller and establish one lock order
  shared by all accelerant clones.
* Add a shared DBUF state field only after its ownership, initialization,
  clone visibility, and recovery semantics are defined.
* Keep the pure transition/recovery planners and tests; they do not imply
  that the runtime hardware transaction exists.

This completes the source-level lock/API audit for the present branch.
It does not complete DBUF power sequencing, MBUS/DDB integration, or
hardware qualification.


## 43. Modeset/DPMS lock-order audit and public-hook serialization

A focused call-path review establishes the following current ownership:

* `intel_set_display_mode()` acquires `sharedInfo.accelerant_lock`
  before it calls `set_display_power_mode(B_DPMS_OFF)` and continues
  through framebuffer replacement, pipe programming, and scanout enable.
  The internal `set_display_power_mode()` helper therefore must not
  acquire this lock itself.
* `intel_move_display()` and `intel_set_indexed_colors()` also acquire
  `accelerant_lock` around their display-register updates.
* The public `intel_set_dpms_mode()` hook previously called
  `set_display_power_mode()` without acquiring the modeset lock. That
  allowed a public DPMS request to interleave with a modeset's pipe and
  framebuffer transaction. The hook now acquires `accelerant_lock`
  around the complete operation and publishes `dpms_mode` only after
  success. The `intel_dpms_mode()` getter takes the same lock while
  reading the shared field.
* This avoids recursive locking: modesets call the internal helper while
  already holding the lock; only the public DPMS hook takes it.
* Gen12+ cursor hooks currently return without programming hardware.
  The Tiger Lake basic DBUF path disables any inherited firmware cursor
  while called from the locked modeset path. There is no active ADL-P
  hardware cursor transaction to serialize yet.
* The ADL-P PCODE watermark-latency helper's prototype documents that
  its caller holds `accelerant_lock`, which is consistent with using
  this lock as the current modeset/DPMS serialization boundary.

Source change: `dpms.cpp` now serializes the public DPMS getter and setter
with `accelerant_lock`. This establishes the currently missing public
DPMS/modeset exclusion without introducing a second lock or changing the
internal helper's calling convention.

Remaining audit boundary: the full call graph for every pipe power,
port power, cursor, and future DBUF caller still needs review before the
ADL-P DBUF routine is added. In particular, any future DBUF API must state
whether its caller already holds `accelerant_lock`; it must not silently
take the same non-recursive lock a second time. The lock provides
accelerant-clone shared serialization, but it does not establish Intel's
hardware transition timing or authorize ADL-P MMIO.

## 44. Modeset DPMS restore error propagation audit (2026-12-18)

The complete `intel_set_display_mode()` tail was rechecked after the public DPMS
hook was serialized in section 43. The initial DPMS-off transition already
propagates failure before the old framebuffer is released. The Gen4 restore
path also already propagated failure and retained the new framebuffer because
a partially resumed pipe may fetch from it.

Two other restore paths did not follow that rule:

- The Tiger Lake path programmed the new plane pitch and shared mode state,
  then called `set_display_power_mode(sharedInfo.dpms_mode)` without checking
  its return value.
- The generic non-Gen4 path likewise ignored the restore result after the
  replacement framebuffer had been installed.

Both paths now check the returned `status_t` and return the error. They do not
free or roll back the replacement framebuffer: after a failed resume, hardware
may have partially resumed and could already be fetching from that surface.
This preserves the fail-safe framebuffer lifetime rule instead of reporting a
successful modeset when the display-power transition failed.

The remaining framebuffer-allocation fallback still attempts to restore the
previous DPMS state after successfully allocating and publishing a fallback
surface. Its allocation failure remains the primary operation error; a future
cleanup should log/propagate a failed fallback resume distinctly without
discarding the fallback surface.

This is a software error-propagation correction, not new hardware support.
No ADL-P DBUF/MBUS register programming was enabled, and no build or physical
hardware test is implied by this commit.

## 45. Backlight hook serialization audit (2026-12-18)

The public brightness hooks access PWM and, on older systems, legacy brightness
state while the DPMS path can change panel power. Neither hook previously used
the shared accelerant serialization lock.

Both `intel_set_brightness()` and `intel_get_brightness()` now acquire
`shared_info.accelerant_lock` after validating their arguments. This keeps
PWM register reads/writes coherent with the modeset and DPMS paths and follows
the public-hook lock-boundary rule from section 43. The lock is not acquired
inside lower-level panel helpers, so modeset can continue to call those helpers
while already owning the lock without recursive acquisition.

The audit does not establish a separate lock hierarchy for kernel PCODE,
firmware sideband access, or every port AUX transaction. Those remain distinct
serialization domains and must be audited before adding an ADL-P DBUF
transaction. In particular, the PCODE kernel ioctl's internal lock must not be
assumed to serialize arbitrary MMIO or firmware operations.

This is a synchronization hardening change only. It does not enable ADL-P live
DBUF/MBUS programming or qualify hardware timing. Build and runtime regression
testing remain required.

## 46. Port power and AUX transaction lock-boundary audit (2026-12-18)

The port call graph was inspected in `Ports.cpp` and `Ports.h` after the
modeset/DPMS and backlight hooks were moved under
`shared_info.accelerant_lock`.

### Findings

- `set_display_power_mode()` calls `enable_all_pipes()` for both DPMS-on and
  non-on transitions. The public DPMS hook acquires
  `accelerant_lock`; `intel_set_display_mode()` already owns that lock
  before calling the internal helper. The helper must remain lock-neutral.
- `Port::Power()` delegates to the assigned pipe. Gen4 G45-family ports use
  the bounded `EnableGen4()` / `QuiesceGen4()` operations; other generations
  use the ordinary pipe enable path. Do not add a second accelerant lock in
  `Port::Power()` or the pipe helpers without proving all callers, since
  modeset/DPMS already own the shared lock.
- DisplayPort AUX setup powers AUX2 on Gen11+ and waits up to 1000 us for the
  power-well state before exposing the bus. AUX transfers separately wait for
  BUSY to clear, issue the request, and use a bounded 10 ms completion wait.
  A still-BUSY controller is returned as `B_BUSY` without acknowledging or
  overwriting its control register.
- `Port::_DpAuxTransfer()` has no per-channel transaction lock in the
  inspected `Port` object. The short BUSY pre-check is not a mutual-exclusion
  primitive: two accelerant clients can both observe BUSY clear and race their
  data/control writes. The five retries and controller BUSY bit do not make
  that check atomic.
- `Port::GetEDID()` constructs a temporary `i2c_bus` and invokes the
  configured DDC callback. Native DPCD access also calls the same AUX
  transfer implementation. Therefore any serialization fix must cover both
  I2C-over-AUX and native AUX, and must be keyed to the physical AUX channel,
  not merely to a single `Port` instance: different ports can potentially
  share a channel mapping.
- The accelerant shared lock is a candidate outer serialization boundary for
  display transactions, but taking it inside the AUX callback is not yet
  justified. EDID/DDC discovery can be initiated from port setup paths, and
  nested acquisition while modeset already owns the lock would deadlock.
  Conversely, relying on the callback caller to hold it is unsafe until every
  callback entry path is audited, including DDC helpers and accelerant clones.

### Decision

Do not add a speculative lock inside `_DpAuxTransfer()`. Before implementing
AUX serialization, establish a per-physical-channel lock lifecycle shared by
all port objects and accelerant clones, or prove a single existing outer lock
covers every callback entry without recursion. The lock must be sleepable
because the transfer path uses `snooze()` and bounded waits; a spinlock is
not suitable. Initialization/teardown must handle clone lifetime and partial
accelerant initialization.

This audit identifies a real concurrency hardening item but does not establish
that AUX operations currently race on all hardware. No new DBUF/MBUS register
programming is enabled. Hardware power-well semantics and Display IP 13 AUX
requirements remain subject to the relevant PRM/BSpec.


## 47. AUX serialization scope and shared-lock design (2026-12-18)

The follow-up source trace confirms that AUX serialization must cover a complete logical transfer, not merely the low-level MMIO launch. `Port::_DpAuxSendReceive()` emits address-only I2C requests, one or more payload chunks, MOT sequencing, and DEFER retries. `Port::_DpAuxNativeRead()` and `_DpAuxNativeWrite()` likewise issue multiple 16-byte chunks. A lock acquired only around each call to the low-level `_DpAuxTransfer(transmitBuffer, ...)` would still permit another client to interleave between chunks and corrupt an I2C-over-AUX MOT transaction or split a DPCD operation.

The physical channel is selected by `Port::_DpAuxChannel()`, sourced from the VBT child-device configuration; multiple `Port` objects may therefore address the same AUX engine. Lock ownership must be keyed by the resolved physical channel, not by `Port*`. The channel enum currently declares AUX A through I, while the VBT conversion explicitly maps B through F and falls back to A for other values. Do not silently assume G-I are usable just because enum constants exist; verify the VBT encoding and register layout before expanding the mapping.

The shared `intel_shared_info` currently contains `accelerant_lock` and `engine_lock`. Reusing `accelerant_lock` inside AUX is unsafe: DisplayPort link setup can issue AUX operations while a modeset already holds that lock, and the primary accelerant performs port probing/EDID after lock initialization. Taking the same non-recursive lock from the AUX callback could deadlock. A per-physical-channel sleepable lock set in shared memory is the viable direction because accelerant clones share `intel_shared_info`, and the low-level transfer waits with `snooze()`; a spinlock is unsuitable.

Before implementing that lock set, confirm the exact lifetime contract for shared locks and all teardown paths. Initialize every supported channel lock before `probe_ports()` can call EDID/AUX, unwind partially initialized locks on every init failure, and destroy them only when the primary accelerant is being torn down after clones can no longer use the shared area. Clones must not initialize or destroy these locks. If the shared-info area is recreated or retained across accelerant opens, verify whether lock storage is initialized exactly once rather than blindly reinitializing live semaphores.

Required implementation shape once lifecycle is established:

- Resolve and validate the AUX channel before acquiring its lock.
- Acquire the channel lock around each complete logical I2C-over-AUX transaction, including all chunks, MOT state, and DEFER retries; do the same for complete native DPCD read/write sequences.
- Keep the low-level MMIO helper lock-neutral so nested helpers do not recursively acquire the same lock.
- Ensure every early return releases the lock, preferably with a scoped guard supported by this codebase or a single cleanup path.
- Preserve the existing bounded BUSY/completion waits and error propagation; serialization is not a substitute for controller timeout handling.
- Add tests for same-channel exclusion, independent-channel concurrency, multi-chunk non-interleaving, DEFER retry retention, initialization unwind, and clone sharing.

No AUX lock was added in this audit. The codebase's shared-lock lifecycle and clone contract must be verified before a source change; this document records the safe acquisition boundary and avoids introducing an unreviewed deadlock or shared-lock lifetime bug.

## 47. Shared AUX transaction serialization implementation (2026-12-18)

The previously identified AUX race is now addressed in the accelerant source:

- `intel_shared_info` carries one sleepable `struct lock` per AUX channel. The locks live in the kernel-created cloneable shared-info area, so all accelerant clones serialize against the same physical channel rather than owning unrelated per-process locks.
- The primary accelerant initializes all channel locks immediately after mapping shared info and before `initialize_tgl_display_core_early()`. This ordering is required because early display setup may probe DPCD/EDID before the ordinary accelerant and engine locks are initialized.
- Partial lock initialization is rolled back. Early-display initialization failure, later shared-lock initialization failure, mode-list creation failure, and primary accelerant teardown all release the AUX locks.
- I2C-over-AUX holds its channel lock across the complete callback operation: address phase, payload chunks, MOT sequencing, and DEFER retries. Native DPCD read/write holds the same lock across all 16-byte chunks.
- The low-level AUX MMIO helper remains lock-neutral. This avoids recursive acquisition when a logical operation issues multiple low-level commands and keeps the lock boundary at the protocol transaction, not the individual register write.

The implementation intentionally uses the existing sleepable accelerant lock primitive rather than a spinlock because AUX paths include bounded waits and `snooze()`. The channel is derived from the VBT AUX mapping and indexes the shared lock array.

Validation status: source changes were reviewed against the current call graph and initialization/cleanup paths, but no Haiku build, automated concurrency test, or physical AUX/EDID hardware test was run in this continuation. The existing AUX2 power-well setup is a separate shared-register power sequencing path and remains subject to its own serialization audit.

## 48. AUX2 shared power-well serialization (2026-12-18)

The Gen11+ AUX2 power-well setup path was audited separately from per-channel
protocol serialization. `ICL_PWR_WELL_CTL_AUX2` is shared state: two ports can
otherwise race the request-bit read/modify/write or observe the state bit while
another caller is still performing the transition.

The accelerant now has a dedicated sleepable `aux_power_well_lock` in
`intel_shared_info`, initialized and destroyed with the per-channel AUX locks.
`Port::_SetupDpAuxI2c()` holds it across the register read, request-bit update,
and bounded 1000-us state acknowledgement poll. The lock is shared by clones
and is distinct from per-channel protocol locks; no nesting with a channel lock
is introduced by this setup path.

This change serializes the software request/poll sequence. It does not establish
that the AUX2 well requires no additional force-wake, runtime-PM, or platform
power-domain reference; those requirements remain to be checked against the
applicable Display Engine PRM/BSpec and the driver's power-well ownership model.
The existing 1000-us bound is retained, not generalized to other power wells.

Validation: source-level initialization/rollback and call-path review only.
No build, automated concurrency test, or physical Gen11+ AUX hardware test was
run. CI reports no status checks for the latest branch commit.
