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
