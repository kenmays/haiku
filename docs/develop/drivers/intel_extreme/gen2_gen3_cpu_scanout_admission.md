# Gen2–Gen3 CPU framebuffer admission audit

## Scope

This audit records the evidence required before the CPU-only 2D raster path in
`engine.cpp` may write to a Gen2 or Gen3 scanout framebuffer. It does not
enable any additional device family.

The admission check must validate both sides of the mapping:

- the active display plane's source surface and scanout format; and
- the CPU-visible graphics aperture mapping, including its GTT translation,
  bounds, and cache policy.

A valid plane register snapshot alone is not sufficient.

## Confirmed legacy display register layout

The legacy primary plane uses:

| Register | Offset | Purpose |
| --- | ---: | --- |
| DSPACNTR | 0x70180 | Primary plane control and pixel format |
| DSPABASE | 0x70184 | Primary plane base address |
| DSPASTRIDE | 0x70188 | Primary plane pitch |

The legacy base register is not the later `DSPSURF` register. The Gen4+
validator based on surface plus linear offset must not be reused for Gen2–Gen3
without an explicit chipset-specific translation of the register semantics.

The control register must be checked for plane enable, pixel format, and any
platform-specific tiling or rotation controls documented for that device.
The stride must agree with the software framebuffer pitch. The base must agree
with the framebuffer offset after applying only documented address masks and
alignment rules. The visible rectangle and virtual surface extent must remain
inside the mapped aperture.

## Confirmed 915G graphics memory map

The Intel 915G/915GV/915GL/910GL chipset datasheet describes three distinct
ranges:

- MMADR: graphics control-register access;
- GMADR: graphics memory aperture translated through the GTT; and
- GTTADR: access to the graphics translation table.

For this chipset family, GTTADR is a 256-KB range with its base in PCI
configuration bits [31:18]. The same datasheet identifies the aperture as
prefetchable/USWC for processor write combining. It also documents graphics
stolen memory separately from the GTT aperture.

Consequences for a CPU framebuffer validator:

1. Do not treat the GTT table mapping as the framebuffer aperture.
2. Do not infer the framebuffer's physical backing from GMADR alone.
3. Do not assume that a GTT entry is valid merely because the aperture address
   falls within GMADR.
4. Confirm the actual PTE format and the active GTT programming path for the
   exact chipset before admitting CPU writes.
5. Confirm the mapping's effective cache policy rather than relying on the
   existence of a prefetchable PCI BAR.

## Family separation required

The current broad generation gate must not be extended to all Gen2/Gen3 IDs.
At minimum, the audit must keep separate profiles for:

- i830/i845/i855-era devices;
- i915/i945-era devices; and
- G33/Pineview-era devices.

The 915G datasheet is evidence for the 915G/915GV/915GL/910GL GMCH family. It
does not establish the GTT format, display plane programming rules, or memory
coherency rules for every i830/i845/i855 or G33/Pineview variant.

Likewise, later Intel processor datasheets describing the GTTMMADR alias and
snooped PTE writes must not be back-projected onto these older chipsets.

## Admission prerequisites still outstanding

No Gen2–Gen3 profile should be admitted until all of the following are
verified against the exact chipset's Intel datasheet/PRM and existing Haiku
kernel mapping implementation:

- PCI device ID to chipset profile mapping;
- primary plane register offsets and bit definitions;
- plane base address mask, alignment, and address interpretation;
- stride units and legal values;
- supported linear pixel formats;
- source-size and display-position semantics;
- GTT PTE width, valid/present bits, address bits, and reserved bits;
- stolen-memory versus GTT-backed surface behavior;
- aperture size and address bounds;
- CPU mapping cache attributes and required ordering/flush operations; and
- safe interaction with the kernel's GTT allocation, bind, and unbind paths.

The Gen2–Gen3 path must also reject tiled or otherwise non-linear scanout. A
CPU raster path cannot safely write a tiled surface using linear row/pixel
address arithmetic.

## Current implementation status

- CPU raster primitives exist and do not submit GPU BLT/render commands.
- The fill-span hook is enabled.
- Gen2–Gen3 framebuffer admission remains disabled.
- No kernel changes are made by this audit.
- No hardware qualification is claimed.

The next code change should be a pure, unit-testable legacy plane validator
that accepts a captured register snapshot and an explicit chipset profile.
It should not read MMIO itself. The caller should only collect registers known
to be safe to read on the active platform. The validator must be wired into
`cpu_framebuffer_is_valid()` only after the matching GTT and cache-policy
checks are available.
