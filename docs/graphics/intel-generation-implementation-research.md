# Intel graphics generation implementation research

## Policy and evidence standard

Intel PRMs, chipset datasheets, and platform design guides are normative. Linux i915 and historical drivers are corroborating implementation references, not hardware authorities.

The rendering policy is CPU-only software 2D on every generation. Do not submit GPU render or BLT/BCS commands for 2D drawing. Display scanout, hardware cursor, overlay/sprite planes, vblank, and memory translation are separate capabilities. PCI-ID recognition is not generation support.

## Research findings

### 855GM/855GME

Intel's official 855GM/855GME GMCH datasheet identifies the integrated graphics controller as Device 2, distinct from the host bridge/DRAM controller Device 0. The Intel 855GM platform design guide lists a 350 MHz integrated 24-bit RAMDAC and hardware color-cursor support.

This confirms a hardware color-cursor capability on the analog display path for the documented 855GM platform. It does not prove Haiku cursor programming, digital-output cursor behavior, or identical behavior on 865. The matching IGD display register reference is still needed for cursor dimensions, format, hotspot, base alignment, activation/latch sequence, and vblank behavior.

### 830M/845G GTT address roles

The 845G datasheet's Device 0 ATTBASE register at PCI configuration offset B8h is the AGP Graphics Aperture Translation Table base in main SDRAM, used by GMCH aperture translation/GTLB. It is not the IGD's GTT PTE-update alias.

The Intel 810 PRM documents an adjacent-family IGD GTT update window at MMIO 0x10000-0x1FFFF. Writes through that range update GTT entries and invalidate corresponding internal translation-cache entries. The backing GTT is in system memory and its base is controlled by PGTBL_CTL. Historical Linux i8xx code corroborates this split for 830M/845G: PGTBL_CTL provides the backing-table bus address while CPU PTE writes use graphics MMIO plus 0x10000.

Qualification: the Intel 810 PRM is not a direct 830M/845G PRM. Exact update-window size and write semantics still require 830M/845G-specific authoritative confirmation. Do not generalize the 810 range to 855/865.

The current Haiku 8xx mapping still treats the PGTBL_CTL-derived address as the CPU PTE-write mapping. Its zero-base fallback substitutes MMIO+GTT offset for that backing address and then maps it as backing storage. These are distinct address roles. Before enabling Gen2 mapping, represent separately: backing physical base, PTE update alias, active PTE count, and allocated backing-table byte size.

For a 64 MiB aperture, active payload is 16,384 32-bit entries = 64 KiB. For 128 MiB, it is 32,768 entries = 128 KiB. Historical Linux i830 code indicates a 128 KiB GATT allocation may be used even for a 64 MiB aperture. Direct Intel evidence has not resolved this discrepancy. Do not change backing allocation size until the required hardware allocation and accessible-entry count are established.

### Gen4 GTT architecture

The Intel 965/G35 PRM describes global GTT and PPGTT as physically contiguous, page-aligned arrays of 32-bit PTEs in main memory. PPGTT is per-process/per-context; display and cursor clients use global virtual memory. Therefore display/cursor mappings must be present in the global address space even when PPGTT is available.

Intel publishes separate 965/G35 PRM volumes for Graphics Core, 3D/Media, Display Registers, and Subsystem/Cores. The Graphics Core volume is not sufficient to implement display planes or cursor; use the Display Registers volume for register sequences and restrictions.

### Gen5 and later reference structure

Intel's public Broadwell PRM is split into command/register/structure references and functional volumes, including Memory Views, Display, PCIe Configuration, MMIO, and Workarounds. The Ivy Bridge PRM similarly separates memory/commands, display engines, PCI registers, and Blitter. Keep memory translation, display programming, and command engines as separate audits. Blitter documentation is relevant to proving that BCS is not exposed as the CPU-only 2D renderer; do not implement a GPU BLT path.

## Generation research matrix

| Generation | Intel authorities required | Completion audit |
|---|---|---|
| Gen2 830M/845G | 830 family datasheet; 845G/GL/GV datasheet; chipset-specific IGD register material; 810 PRM only as adjacent-family corroboration | GMS/GTT geometry, stolen memory, PGTBL_CTL backing, alias bounds, PTE/cache bits, display plane, cursor, vblank, reset and CPU framebuffer mapping |
| Gen2.5 855GM/865G | 855GM/855GME GMCH datasheet and platform design guide; 865G datasheet and IGD register material | Function ownership, GTT alias/PTE format per chipset, display/cursor registers, panel/analog/digital routing, overlay, vblank and cache policy |
| Gen3 915/945 | Matching 915G/915GM and 945G/945GM datasheets/PRMs | GTT base/size/PTE encoding, stolen memory, plane formats/pitches, cursor variants, panel fitter, interrupts/vblank, modeset/teardown |
| Gen4 965/G33/GM45/G45 | Intel 965/G35/G45 PRM volumes 1-4 and matching datasheets | GGTT/PPGTT, GTTADR writes, PTE/cache attributes, plane/cursor variants, watermark/FIFO, LVDS/DVO routing, vblank and power sequencing |
| Gen5 Ironlake | Ironlake PRM volumes for display, memory interface, PCI and MMIO | Split CPU/PCH display architecture, GGTT/PTE behavior, pipe/transcoder/PCH routing, cursor/sprite, watermarks, interrupts and panel power |
| Gen6 Sandy Bridge | Sandy Bridge PRM memory, MMIO, display and PCI volumes | GGTT/cache control, plane/cursor/sprite, FDI/PCH, vblank, power wells, CPU mapping and teardown |
| Gen7 Ivy Bridge | Ivy Bridge PRM volumes 1a-1g, 3a-3d and 4a-4c | GGTT/PTE, plane/cursor/sprite formats, watermark, pipe routing, vblank/interrupts and panel/DP/HDMI sequencing |
| Gen7.5 Haswell | Haswell PRM volumes 1-12, especially Memory Views, Display, PCIe Configuration and MMIO | 8086:0412 platform config, GGTT/PPGTT, A/B/C plane/sprite/cursor routing, formats/stride, watermarks, vblank, power wells, modeset/teardown |
| Gen8 Broadwell | Broadwell PRM volumes 1-15, especially Memory Views, Display, PCIe, MMIO and Workarounds | GGTT/PPGTT, display topology, cursor/plane restrictions, workarounds, watermark, power and reset |
| Gen9 through Xe2 | Exact PRM and platform datasheet for each family; no neighboring-family assumptions | GGTT/PTE, display topology, cursor/plane capabilities, watermark, power, interrupts and exact PCI IDs |

This is a research roadmap, not a support declaration. Where a chipset-specific PRM is unavailable and only a datasheet or adjacent-family PRM exists, mark the register behavior unverified and keep the feature disabled until primary evidence is found.

## Cross-cutting implementation requirements

### CPU framebuffer and GART

1. Validate linear scanout base, byte pitch, pixel format, dimensions, allocation size, physical backing and addressability.
2. Prove the CPU mapping addresses the same storage the active display plane scans out. GART aperture and GMADR BAR are not interchangeable by assumption.
3. Establish cache attributes for every mapping. Write-combining does not replace correct PTE cache bits or chipset snooping rules.
4. Use checked arithmetic for pitch*height, page counts, offsets and aperture bounds.
5. Pin backing pages until GTT entries are invalidated and hardware is quiescent. On failed unbind, retain pages still potentially referenced by hardware.
6. Model mode change, suspend/resume, GPU reset, close and failed initialization as explicit lifetime transitions.

### CPU-only rendering and tearing

1. Raster hooks write only to the validated CPU framebuffer and serialize with modesets/viewport changes.
2. Flush write-combining stores before publishing synchronous completion.
3. A CPU sync token represents completion of CPU stores only. It is not a hardware BCS completion fence.
4. Prevent framebuffer replacement while a CPU renderer holds its lock.
5. A CPU store fence does not make direct writes to the currently scanned buffer tear-free. Tear-free presentation needs a supported page-flip/vblank path or documented safe update strategy.
6. Test odd pitches, supported formats, clipping, overlap, pan, resize, modeset and repeated teardown.

### Cursor and overlay/sprite planes

1. Hardware cursor is independent of 2D drawing acceleration.
2. Obtain per-platform cursor plane count, dimensions, format, alpha/key behavior, hotspot, alignment, address space and latch/vblank rules from the Display PRM.
3. Validate cursor-buffer pinning/retirement on disable, modeset, close and reset.
4. Overlay/sprite planes need independent routing, format, stride, scaling, color conversion and vblank validation. Never infer A/B routing from another generation.

### Validation

- Add table-driven tests for generation-specific decoders and PTE encoders, including reserved encodings and overflow.
- Test GTT alias bounds, active PTE count vs backing allocation, partial bind rollback, failed-unbind retention and teardown.
- Test framebuffer pitch/format/size and unsupported layouts.
- Test cursor/plane state machines for enable, update, disable, modeset, timeout and buffer retirement.
- Build the kernel driver, accelerant and test targets for affected configurations. Run static analysis where supported.
- Emulator tests are not hardware proof. Record physical tests by PCI ID, stepping, BIOS, connector, mode, pixel format and observed result.

## Immediate blockers in priority order

1. Find direct 830M/845G IGD evidence for GTT alias size and PTE/cache bits; settle whether 64 MiB aperture mode reserves 64 or 128 KiB for backing storage.
2. Locate the exact Haiku legacy GTT alias constant and verify MMIO BAR coverage before changing 8xx mapping.
3. Audit 855/865 independently; do not carry 830/845 assumptions across the broad 8xx family test.
4. Complete 915/945 PTE, stolen-memory, display, cursor and panel research.
5. Build a per-generation capability matrix for CPU framebuffer safety, hardware cursor, overlay/sprite, vblank/page flip and outputs.
6. Complete Haswell 8086:0412 display/GTT validation from its own PRM, including pipe/plane routing and format/stride.
7. Reconcile all command submission paths with CPU-only 2D policy; do not expose GPU BLT/BCS as the 2D engine.

## References

- Intel 855GM/855GME GMCH Datasheet: https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf
- Intel 855GM/855GME Platform Design Guide: https://www.intel.com/content/dam/doc/design-guide/855gm-855gme-chipset-platform-design-guide.pdf
- Intel 845G/845GL/845GV Datasheet, 290746-002: https://bitsavers.org/components/intel/_dataSheets/290746-002_845G_845GL_845GV_Chipset_200210.pdf
- Intel 965/G35 PRM: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-965-and-g35-chipset.html
- Intel Ivy Bridge PRM: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2012.html
- Intel Haswell PRM: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2013.html
- Intel Broadwell PRM: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/broadwell.html
- Intel 810 PRM adjacent-family GTT evidence: https://www.x.org/docs/intel/810/810.pdf
- Linux i915 memory-management overview: https://www.kernel.org/doc/html/v6.9/gpu/i915.html
- Historical Linux i830/845 GTT implementation: https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/%2B/linux-2.5.54/drivers/char/agp/intel-agp.c

## Validation status

Research consolidation only; no driver behavior changed by this document. No build, unit test, emulator run or physical-hardware validation is claimed. Gen2-Gen5 CPU drawing remains gated by existing safety checks. GPU BLT/BCS drawing remains disabled by policy.


## 855GM/855GME display capabilities: direct Intel datasheet evidence

The Intel 855GM/855GME GMCH Datasheet, Order Number 252615-002 (September
2003), section 6.4.6 (printed page 157), states that the GMCH supports two
hardware cursors. The usual cursor size is fixed at 64 x 64; the plane has
fixed top Z-order, supports legacy invert behavior and true-color alpha
blending, can be assigned to pipe A or B, and can be dynamically switched
between pipes when both are running. Cursor data may be indexed (2-bit indices
through a four-entry palette) or true color. Section 6.4.6.2 documents the
popup plane as a second cursor/icon with separate indexed color behavior and
VGA-mode limitations.

Section 6.4.7 documents one overlay plane and scalar. It may be connected to
primary or secondary display or bypassed; the datasheet describes source and
destination chromakeying, alpha behavior, gamma correction, YUV-to-RGB
conversion, and color controls. The overlay's simultaneous-display limits
and routing restrictions must be honored. This is display composition/video
functionality, not proof of a GPU BLT path being required for ordinary 2D
rasterization.

The same datasheet's register description identifies Device 2 as the IGD and
lists its GMADR, MMADR and IOBAR. MMADR reserves 512 KiB for IGD registers and
instruction ports (section 4.11.11, printed page 127). This establishes the
size of the mapped register resource, but the datasheet text located so far
does not explicitly identify the GTT PTE update alias or its exact extent.

### Haiku's legacy alias constant

Inspection of the active branch's
`headers/private/graphics/intel_extreme/intel_extreme.h` finds:

- `INTEL_PAGE_TABLE_CONTROL = 0x02020`
- `i830_GTT_BASE = 0x10000`, with the existing comment `(- 0x2ffff)`
- `i965_GTT_BASE = 0x80000`, with the existing comment `(- 0xfffff)`

The 0x10000-0x2ffff interval is 128 KiB. The 855GM MMADR BAR's 512 KiB
resource is large enough to contain this interval if based at the expected
MMIO origin. Historical Linux i8xx code also uses MMIO + 0x10000 for GTT PTE
updates on 830M, 845G, 855GM and 865-class devices. These facts strongly
corroborate the legacy Haiku constant and its 128 KiB extent, but the 855GM
datasheet register description found here does not itself call this range a
GTT update alias. Treat the semantic proof as chipset-family corroboration,
not direct Intel text, until the corresponding GTT programming description
or PRM is located.

The existing Haiku range comment is useful evidence of intended bounds, not
a hardware authority. Before using it in code, verify the exact BAR index,
resource length, register mapping base, and PTE count for each 8xx model.
Do not apply the same bounds to all 8xx devices without per-family validation.

### Updated 855GM cursor capability classification

For 855GM/855GME, mark the following as hardware-present according to Intel:
- two cursor planes with the documented normal 64 x 64 size and format modes;
- cursor-to-pipe assignment and dynamic pipe switching;
- a separate popup/icon plane;
- one overlay plane/scalar with documented color and video processing.

Mark the following as not yet proven implemented in Haiku:
- cursor register programming and buffer format/layout;
- popup plane programming;
- overlay plane allocation, routing, format and synchronization;
- cursor/overlay buffer lifetime across modeset, suspend and device teardown.

Do not transfer these capabilities or limitations to 830M/845G, 865G, or later
generations without their own Intel references.


## Primary-source correction: 855GM datasheet and the legacy GTT alias

The current Intel-hosted 855GM/855GME GMCH Datasheet is Order Number
252615-005 (April 2005). Its section 4.11 identifies the IGD as Device 2,
Function 0 and documents GMADR at PCI offset 10h, MMADR at 14h, and IOBAR at
18h. Section 4.11.11 states that MMADR allocates 512 KiB for IGD registers
and instruction ports. This is stronger primary-source evidence for the
resource layout than the older 252615-002 mirror used for the display feature
description. The current Intel-hosted copy is linked below.

The 855 datasheet does not, in the portions examined, name the 0x10000 GTT
PTE-update alias or define its semantics. Haiku's header comment gives a
128 KiB range (0x10000-0x2ffff), and the 512 KiB MMADR resource contains that
offset interval. Historical Linux i8xx code applies the same +0x10000 update
address to 830M, 845G, 855GM and 865-class devices. Thus the mapping is
strongly corroborated, but the semantic rule still is not directly quoted
from the 855 datasheet. Keep the 855 mapping as a separately verified
implementation target only after checking the exact 855 GTT programming
description and PTE encoding; do not infer 830/845 details from 855.

The 855GM display feature description cited above is in Intel Order Number
252615-002, section 6.4.6-6.4.7, pages 157-158. The 2005 252615-005 revision
should be preferred for configuration-register facts; verify whether later
revision changes or errata affect cursor/overlay details before implementing
them.

Primary-source link:
- Intel 855GM/855GME GMCH Datasheet, Order Number 252615-005:
  https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf


## 855GM/855GME cursor and overlay: current Intel revision checked

The April 2005 Intel 855GM/855GME GMCH Datasheet, Order Number
252615-005, was checked directly at its functional-description section. This
revision itself contains the cursor and overlay descriptions; the earlier
reference to Order Number 252615-002 is not needed to establish these
functional capabilities.

In revision 252615-005:
- Section 6.4.6 (printed page 150) documents two hardware cursor planes,
  normally fixed at 64 x 64 and top Z-order, with legacy invert and true-color
  alpha blend behavior. A cursor can be assigned to pipe A or B and switched
  between them while both pipes run.
- Section 6.4.6.1 documents indexed cursor pixels using a four-entry palette
  and 2-bit indices, including transparent/invert/palette interpretations.
- Sections 6.4.6.2-6.4.6.3 document the popup plane as a second cursor/icon
  and its indexed format, including the VGA-mode 32-bpp limitation.
- Section 6.4.7 (printed pages 151-152) documents one overlay plane/scalar,
  routing to primary or secondary display or bypass, plus chromakey,
  alpha-related behavior, gamma, YUV-to-RGB conversion and color controls.

This revision-005 confirmation supersedes the older-revision citation for
these functional facts. It does not supply enough implementation detail by
itself: the driver still needs the exact cursor/popup MMIO register definitions,
buffer address and alignment rules, pixel packing and pitch, coordinate and
hotspot semantics, pipe-selection/latch behavior, and safe update/retirement
sequence from the appropriate Intel display programming reference. Do not
derive those details from later-generation register layouts.

Haiku source inspection still finds no demonstrated 855GM cursor programming
path. The common accelerant initialization constructs Pipe objects, while
the exposed cursor lifecycle helpers found in accelerant.h are explicitly
Haswell-specific. Existing overlay code is a separate feature path and must
not be treated as cursor support or as ordinary 2D rendering. Keep the
CPU-only 2D raster policy unchanged; display cursor and video overlay planes
are independent display-composition features, not a reason to enable BLT/BCS
drawing.

Primary-source reference:
- Intel 855GM/855GME GMCH Datasheet, Order Number 252615-005, April 2005,
  sections 6.4.6-6.4.7, printed pages 150-152:
  https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf


### 855GM AGP ATTBASE is not the IGD global GTT

Revision 252615-005 section 4.8.31 (printed page 84) defines Device 0
ATTBASE at configuration offset B8h-BBh as the base of the Graphics Aperture
Translation Table in main DDR SDRAM. The GMCH uses this table, including its
GTLB, to translate Graphics Aperture addresses into physical DDR SDRAM
addresses; the base is 4 KiB aligned. This is the AGP graphics-aperture
translation mechanism and must not be confused with the IGD's global GTT
backing table selected through the IGD PGTBL_CTL register, nor with a
memory-mapped PTE update alias.

The current 855GM/855GME datasheet's Device 2 IGD PCI configuration register
list documents GMADR, MMADR and IOBAR, but the searched revision does not
define PGTBL_CTL, name the global GTT, or describe the 0x10000 PTE update
alias. Therefore ATTBASE cannot close the outstanding Gen2.5 IGD GTT
implementation gap. Keep these address spaces and their backing allocations
separate in code and documentation.

Reference: Intel 855GM/855GME GMCH Datasheet, Order Number 252615-005,
sections 4.8.30-4.8.31 (printed pages 83-84) and 4.11 (IGD configuration
register list):
https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf


## 865G/865GV cursor, pipe and GTT audit

Intel 82865G/82865GV GMCH Datasheet, Order Number 252514-005 (February
2004), section 5.4.4.1, describes a cursor plane with a normally fixed
64 x 64 size and fixed top Z-order, with legacy inversion behavior. Unlike
the 855GM datasheet, the 865G functional description's pipe section states
that the display consists of a single pipe. Do not carry the 855GM dual-pipe
cursor assignment/switching model onto 865G.

The same 865G datasheet section 5.4.4.2 describes the overlay engine and
its video/graphics composition behavior. These are display-plane features,
not proof of ordinary CPU-rendering support or a requirement to enable the
GPU BLT engine.

### Haiku cursor source audit

The active branch contains:
- `cursor.cpp`: runtime cursor entry points dispatch only for
  `INTEL_GROUP_HAS`; all other generations return `B_NOT_SUPPORTED` or
  no-op. The source explicitly says non-Haswell register routing, position
  encoding, formats and retirement are not implemented.
- `intel_cursor_registers.h`: metadata includes an
  `INTEL_CURSOR_LAYOUT_I845_865` entry with a single pipe-A register set,
  a separate size register and a physical-address requirement.
- `intel_cursor_capabilities.h`: metadata describes I845/I865 stride and
  dimensions, but it is validation metadata and is not connected to runtime
  cursor programming.
- `Pipes.cpp`: generic pipe configuration does not provide a legacy
  cursor implementation.

The 865G datasheet's 64 x 64 default-size description and the broader
I845/I865 metadata accepting variable sizes are not necessarily contradictory:
the datasheet says "with a few exceptions". However, the exact supported
exceptions, legal size/stride encodings and register semantics must be
verified against the Intel display-register programming reference before
enabling variable sizes. In particular, do not treat the metadata's
maximum-dimension validation as proof that every such size is supported by
each 845/865 stepping.

### 865G translation-table distinction

The 865G datasheet explicitly defines Device 0 ATTBASE (configuration offset
B8h) as the base of the AGP Graphics Aperture Translation Table in main
memory. It explains GTLB caching and requires ATTBASE to be changed only
when the GTLB is disabled. This is the AGP aperture remapping table, not the
IGD global GTT PTE backing table or its MMIO update alias.

The 865G datasheet's Device 2 configuration-register list and functional
chapters reviewed here do not document the IGD global GTT PTE-update alias
at MMIO + 0x10000, nor do they establish the alias extent or global-GTT PTE
cache bits. Therefore the 855GM/865-class Linux legacy implementation
pattern remains corroboration only. Do not derive 865G global-GTT behavior
from ATTBASE.

Primary reference:
- Intel 82865G/82865GV GMCH Datasheet, Order Number 252514-005, February 2004,
  sections 3.5.25-3.5.27 and 5.4.4-5.4.5:
  https://www.mouser.com/catalog/specsheets/intel%20corporation_25251405.pdf

Implementation status: research only. No 865G cursor or GTT runtime path
was added. All non-Haswell cursor operations remain disabled; CPU-only 2D
rendering policy remains unchanged.


## 845G/845GL/845GV cursor and display audit

The Intel 82845G/82845GL/82845GV GMCH Datasheet, Order Number
290746-002 (October 2002), provides direct functional evidence in sections
4.4.2.3-4.4.3 (printed pages 128-130):

- The cursor plane is normally 64 x 64, with a fixed top Z-order; legacy
  display modes may invert the pixels beneath the cursor.
- The GMCH display consists of a single pipe. Do not infer two independent
  cursor pipes from the presence of other display ports.
- The overlay plane is a separate video/graphics composition feature.
- The product feature list identifies hardware color-cursor support and
  32-bit alpha-blended and programmable 3-color transparent cursor modes.

The datasheet's functional chapter does not provide the complete cursor MMIO
register programming sequence, address alignment, pitch/stride encoding,
cursor-buffer address-space requirements, position encoding, or safe update
and retirement sequence. Its Device 2 PCI configuration map documents GMADR
and MMADR, but that alone is not enough to authorize cursor programming.
Do not use a later-generation CURACNTR/CURABASE sequence as a substitute for
the matching 845G display-register reference.

### I845/I865 metadata discrepancy

The active branch's `intel_cursor_capabilities.h` currently groups I845 and
I865 into one `INTEL_CURSOR_PLATFORM_I845_I865` capability entry. Its
dimension validator accepts any nonzero width up to 512 pixels and any
height up to 1023 pixels. The same header's I845 size encoder accepts widths
up to 512 without enforcing the documented/known platform distinction.

A review of Linux i915's legacy cursor implementation shows a materially
different platform split: for 845G and 865G it requires cursor width to be a
multiple of 64 pixels; the maximum width is 64 on 845G and 512 on 865G; and
height is limited by the 10-bit size field (up to 1023). The implementation
also computes the ARGB stride as `roundup_pow_of_two(width) * 4`, selecting
256, 512, 1024, or 2048 bytes, and disables the cursor before changing
base/size/stride. This is useful corroboration, not Intel normative authority.

Therefore the shared I845/I865 metadata validator is too permissive to be
used as an implementation gate. It must be split into chipset-specific
capabilities (at minimum distinct I845 and I865 width limits), and the
stride, physical-address, register-update and cursor-retirement rules must
be verified against Intel register documentation before any runtime path is
enabled. No runtime cursor code was changed in this audit.

Primary source:
- Intel 82845G/82845GL/82845GV GMCH Datasheet, Order Number 290746-002,
  October 2002, sections 4.4.2.3-4.4.3, printed pages 128-130:
  https://bitsavers.org/components/intel/_dataSheets/290746-002_845G_845GL_845GV_Chipset_200210.pdf

Corroborating implementation reference:
- Linux i915 legacy cursor programming and validation:
  https://cos.googlesource.com/third_party/kernel/+/f6740c1899d2ee2c4c9ec5301d4b712d4e706a79/drivers/gpu/drm/i915/intel_display.c
  (see `i845_update_cursor()`, `cursor_size_ok()`, and
  `intel_crtc_update_cursor()`).

Implementation status: Intel confirms the 845G cursor plane and single-pipe
architecture. Register-level runtime programming remains unverified and
disabled. The shared I845/I865 capability metadata is flagged as
over-permissive; no source correction is claimed in this research-only
commit.


## I845/I865 cursor metadata correction

The over-permissive shared I845/I865 capability entry identified above has
now been corrected in `intel_cursor_capabilities.h`:

- I845 and I865 are separate platform identifiers.
- I845 metadata limits cursor width to 64 pixels; I865 permits widths through
  512 pixels.
- Both require widths in 64-pixel increments and independently bound height
  to the 10-bit size field (1-1023).
- The I845 size encoder now rejects widths other than 64.
- The shared legacy dimension validator now applies each platform's maximum
  width rather than treating I845 and I865 as interchangeable.
- The legacy stride-control encoder rejects widths that are not multiples
  of 64.

The platform split and width rules are corroborated by Linux i915's
`cursor_size_ok()` and current `i845_cursor_size_ok()` paths. The 845G
datasheet confirms the hardware cursor plane and single-pipe architecture,
but the complete matching register programming reference is still missing.
Consequently, this is a correction to dormant validation metadata only; it
does not enable cursor programming or prove buffer address/latch semantics.
The metadata header is not currently connected to the runtime cursor path.
No build or hardware validation is claimed for this change.

References:
- Linux i915 legacy cursor validation:
  https://cos.googlesource.com/third_party/kernel/%2B/44e98edcd11a48619b342d8f442d447b094ab2fc/drivers/gpu/drm/i915/intel_display.c
- Current Linux i915 legacy cursor validation:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/%2B/6f8319e3e9a44dd537d17f41565a8453c560a581/drivers/gpu/drm/i915/display/intel_cursor.c
- Intel 845G/GL/GV GMCH Datasheet, Order Number 290746-002:
  https://bitsavers.org/components/intel/_dataSheets/290746-002_845G_845GL_845GV_Chipset_200210.pdf


## GTT backing storage versus update alias: Intel 4 Series primary-source cross-check

The Intel 4 Series Chipset Family Datasheet, section 9.1.10 (GTTMMADR,
printed page 282), explicitly defines the Global GTT modification range as a
PCI memory BAR alias. Software writes PTE values through that alias; PTEs
cannot be written directly to the global GTT backing memory. The device
snoops writes to the alias to invalidate cached translations. The same
register description places GTTADR at GTTMMADR + 2 MiB, with the MMIO base
at GTTMMADR. The companion GMGC/GGMS description identifies preallocated
main memory for the GTT separately from the modification range.

This is direct Intel evidence for the separation of:
- the physical backing-table allocation and base programmed for translation;
- the MMIO/PCI PTE-update alias used by software to modify entries;
- the number of active PTEs and the size of the reserved backing allocation.

It is not evidence that Gen2 830M/845G/855GM/865G use the same BAR layout,
alias offset, alias extent, or GTT allocation geometry. In particular, do
not transplant the 4 Series +2 MiB GTTADR offset to 8xx hardware. The Gen2
fallback in `intel_gart.cpp` still conflates the PGTBL_CTL backing base
with MMIO + `i830_GTT_BASE`; this remains a high-priority unresolved
correctness issue, not a validated workaround. The existing i865 report that
the fallback was needed on one Haiku setup is a compatibility observation,
not proof that the alias address is a valid PGTBL_CTL backing-table address.

Primary Intel references:
- Intel 4 Series Chipset Family Datasheet, section 9.1.10, GTTMMADR:
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/4-chipset-family-datasheet.pdf
- Intel 4 Series Chipset Family Datasheet, section 9.2.18, MGGC/GGMS:
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/4-chipset-family-datasheet.pdf

Validation status: documentation-only clarification. No Gen2 mapping behavior
was changed; no build, unit test, emulator, or hardware validation is claimed.


## Gen2/early Gen3 GTT evidence boundary: ATTBASE is not the IGD GTT base

A review of the Intel 845G/GL/GV GMCH datasheet narrows what can be claimed
from the public chipset documentation:

- Device 2 (integrated graphics) configuration space lists GMADR at 10h and
  MMADR at 14h. Its documented register map does not list a separate GTT
  modification BAR or a GTT backing-base PCI configuration register.
- Device 0 ATTBASE at B8h is explicitly the *Graphics Aperture Translation
  Table Base* in main SDRAM. It belongs to the GMCH AGP aperture translation
  path and its GTLB. The datasheet says it should be changed only with the
  GTLB disabled.
- Therefore ATTBASE must not be substituted for the IGD's internal graphics
  translation table base, and the existence of ATTBASE does not establish
  the IGD PGTBL_CTL backing address or a PTE update alias.

The 865G/865GV datasheet describes the same Device 0 ATTBASE/AGP aperture
translation function. The 855GM datasheet likewise documents AGPCTRL/GTLB
controls separately from the integrated graphics device's GMADR/MMADR
configuration. These are important parallel translation mechanisms, not
proof of the IGD GTT programming interface.

The 810 PRM is useful only as adjacent-family evidence: it explicitly
documents a GTT PTE-write alias at MMIO offsets 10000h–1FFFFh and explains
that alias writes snoop/invalidate graphics TLB entries. No direct Intel
830M/845G/855GM/865G PRM located in this review has yet established that
same alias range and exact PGTBL_CTL programming semantics for each of those
chipsets. The historical i8xx Linux AGP implementation's shared 10000h
offset is corroboration, not an Intel normative source.

Consequently:
- Do not repurpose Device 0 ATTBASE as the Gen2 IGD GTT base.
- Do not treat GMADR or MMADR as proof of the GTT alias range.
- Do not program PGTBL_CTL with MMIO + 10000h merely because the 810 PRM
  documents that offset on 810.
- Keep the current Haiku fallback unmodified pending the exact 830M/845G/
  855GM/865G graphics programming reference or an Intel register definition
  that directly establishes its semantics.
- The i865 fallback remains an observed compatibility workaround only; it
  is not validated by the primary sources collected so far.

Primary references:
- Intel 82845G/GL/GV GMCH Datasheet, Device 2 register map and Device 0
  ATTBASE definition:
  https://bitsavers.org/components/intel/_dataSheets/290746-002_845G_845GL_845GV_Chipset_200210.pdf
- Intel 82865G/865GV GMCH Datasheet, Device 0 ATTBASE definition:
  https://www.ersinelektronik.com/class/INNOVAEditor/assets/rg82865.pdf
- Intel 855GM/855GME GMCH Datasheet, AGPCTRL/GTLB description:
  https://www.intel.co.jp/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf
- Intel 810 Chipset Family PRM, GTT alias section:
  https://downloads.bl4ckb0x.de/download.intel.com/design/chipsets/manuals/29802601.pdf

Validation status: research/documentation only. No Gen2 source changes,
builds, unit tests, or hardware validation were performed.


## Intel 815 PRM: stronger adjacent-family GTT semantics (not 830M proof)

The Intel 82815 Graphics Controller Programmer's Reference Manual, Order
Number 298237-001 (July 2000), provides a particularly complete description of
the earlier integrated-graphics GTT interface. This is direct authority for
82815 only; it is adjacent-family evidence, not a substitute for an 830M,
845G, 855GM, or 865G PRM.

The PRM's section 3.4.1 (printed page 41) states that:
- the graphics controller has a 64 MiB logical graphics address space, mapped
  in 4 KiB pages;
- the GTT is allocated in system RAM and its 4 KiB-aligned physical base is
  programmed through the graphics controller's PGTBL register;
- 16K 32-bit entries form a 64 KiB table;
- PTE writes must go through the graphics MMIO alias at 0x10000-0x1FFFF,
  allowing the controller to snoop writes and invalidate graphics TLBs;
- direct writes to the backing table in system memory are explicitly
  disallowed for coherent updates.

Section 4 (printed page 43) further defines the alias as write-only with
aligned dword/qword access, requires qword alignment for pairs of dword PTEs,
and identifies the PTE fields: valid bit, 4 KiB physical page address, and
T1:T0 target/cache class. The documented encodings distinguish local memory,
non-snooped main memory, cacheable/snooped main memory, and a reserved value.
The PRM also warns that pages mapped through the graphics aperture must be
accessed through that aperture: direct physical accesses to the same backing
pages can violate coherency because aperture reads may prefetch and writes may
remain buffered in the GMCH.

This yields two important constraints for the Haiku audit:
1. A CPU pointer to the GTT backing allocation is not interchangeable with a
   pointer to the GTT update alias. The alias is the coherency-preserving PTE
   write interface.
2. A successful CPU mapping of backing RAM does not by itself prove that CPU
   framebuffer access through the aperture is coherent. PTE cache-class bits
   and the chipset's aperture access path must be checked independently.

The active Haiku source was rechecked against this 815 model. In
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`, the 8xx path reads
`INTEL_PAGE_TABLE_CONTROL` into `gtt_physical_base`, maps that address as
`info.gtt_base`, and `set_gtt_entry()` writes PTE dwords directly through
that mapping. If the register points to ordinary backing RAM, this direct
write path bypasses the update alias required by the 815 PRM. The zero-value
fallback is even more sensitive: it assigns MMIO BAR + `i830_GTT_BASE` to
`gtt_physical_base`, maps it as if it were backing storage, and later writes
that value back to `INTEL_PAGE_TABLE_CONTROL`. The 815 PRM's documented PGTBL
register expects the physical base of the system-memory table, not the MMIO
alias. This is a concrete architectural mismatch against the 815 reference,
but it is not yet proof that the 8xx code is wrong on 830M/845G/855GM/865G;
those chipsets need their own register definition before changing behavior.

The next source change, once validated by the matching Intel documentation,
should model at least two distinct values: the physical backing-table base
programmed into the chipset page-table-base register, and the MMIO alias used
for PTE writes. It must also validate alias BAR coverage and use the
chipset-specific PTE cache/target encoding. The current implementation must
not be described as a confirmed correct 8xx mapping merely because its
fallback has worked on one i865 system.

Do not copy the 815 64 KiB table size, exact alias window, PGTBL register
semantics, or PTE bit layout into Gen2. The 830M/845G/855GM/865G variants may
share concepts while differing in geometry and register definitions. The
current 8xx source must therefore remain unchanged until chipset-specific
Intel documentation confirms the corresponding fields and extents.

Primary reference:
- Intel 82815 Chipset: Graphics Controller PRM, Order Number 298237-001,
  July 2000, sections 3.4.1 and 4, printed pages 41 and 43:
  https://downloads.bl4ckb0x.de/download.intel.com/design/chipsets/manuals/29823701.pdf

Validation status: documentation-only research update. No driver behavior,
build, unit test, or hardware validation changed or is claimed.


## Gen2 implementation audit — remaining blockers

The current source was re-audited in December 2026. This section records source-level findings; it does not authorize enabling Gen2 CPU drawing.

### Current 8xx GTT path: address-role defect

In `src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`, `intel_map()` reads `INTEL_PAGE_TABLE_CONTROL` into `gtt_physical_base`, then maps that physical address as `gtt_base`. `set_gtt_entry()` writes PTEs directly through this mapping. When the register reads zero, the fallback substitutes the IGD MMIO BAR plus `i830_GTT_BASE` into the same `gtt_physical_base` field. `intel_create_aperture()` subsequently writes that field back to `PGTBL_CTL`.

This conflates three different quantities:
- physical backing address of the global GTT;
- MMIO PTE-update alias;
- CPU virtual mapping of the alias used by `set_gtt_entry()`.

The fallback is especially unsafe: an MMIO alias is not a physical backing-table address and must not be programmed into `PGTBL_CTL` as though it were one. Direct Intel 830M/845G/855GM/865G register documentation is still needed before choosing a replacement. Do not merely split the fields and assume the 810 alias range applies to every 8xx chipset.

### GTT backing and stolen-memory accounting

The current `determine_gtt_stolen()` subtracts the GTT table and a 4 KiB BIOS popup reservation only for `INTEL_GROUP_83x` (830M/845G). For `INTEL_GROUP_85x` (855GM/865G), it subtracts only 4 KiB. Historical Linux platform investigation reports the 855 GTT entries at the end of stolen memory and identifies the 855 TSEG/stolen-memory ordering; this is corroboration, not Intel normative evidence. It creates a specific audit item: verify whether 855GM/865G reserve a separate GTT stolen-memory range and whether the current reserved aperture prefix incorrectly includes those bytes. Do not alter the calculation until matching chipset docs establish the layout.

The current 830/845 GTT size calculation derives 64 KiB for a 64 MiB aperture and 128 KiB for a 128 MiB aperture. The 855/865 fallback geometry derives 128 KiB. Active PTE payload and allocated GTT storage are not necessarily identical; confirm the chipset's programmed table size, accessible entry count, and alignment independently.

### PTE format and address width

The 8xx path in `set_gtt_entry()` currently writes the physical address ORed with `GTT_ENTRY_VALID`, with no explicit 8xx cache/mapping-type policy and a 32-bit cast. Historical Intel register definitions distinguish mapping types (uncached, device-cache, cached) and describe the device-cache bit as i830-specific. This is not a sufficient normative basis for choosing a cache type. Required work:
- obtain chipset-specific PTE bit definitions for 830M, 845G, 855GM and 865G;
- establish the correct mapping type for system-memory pages and scratch pages;
- reject physical addresses that cannot be represented by the chipset PTE format rather than silently truncating;
- confirm PTE write width, ordering, and translation-cache invalidation procedure.

### Stolen-memory base discovery

The 8xx driver currently derives a stolen-memory *size* from the GMS field and reserves a prefix of the aperture, but does not independently validate the physical stolen-memory base against chipset registers and the platform's TSEG/TOM/TOUD layout. This matters particularly on 855/865 systems where stolen memory may be placed near the top of DRAM and where 865 address-space placement can interact with PCI allocations. Intel chipset-specific host-bridge documentation must establish the correct base and exclusion rules before any stolen-memory CPU mapping is trusted.

### CPU-only rendering gate

The current accelerant's CPU framebuffer validation rejects generations below 6. Keep that fail-closed gate. For Gen2, proving that the GTT can map GPU-visible pages is not enough to prove that the CPU can safely draw through the graphics aperture. Still required:
- confirmed physical aperture BAR and exact aperture size for each chipset;
- chipset-specific GTT backing/alias programming and valid PTEs;
- CPU mapping cache attributes and ordering for the aperture;
- linear scanout plane format, pitch, base-address alignment and supported dimensions;
- no tiled/fenced interpretation in the CPU renderer;
- page lifetime and GTT unbind/TLB invalidation on every failure and teardown path;
- display synchronization and vblank semantics sufficient to avoid tearing during CPU updates.

No GPU BLT/BCS path is permitted by the project policy. Hardware cursor, overlay, and display planes are separate work and do not satisfy the CPU framebuffer gate.

### Gen2 remaining-work checklist

1. **830M:** locate chipset-specific programming material for PGTBL_CTL, GTT alias range, PTE encoding, stolen-memory base, and display plane. Intel 810 PRM is adjacent-family evidence only.
2. **845G/GL/GV:** establish whether the internal GTT alias/backing layout matches 830M; do not use Device 0 ATTBASE as an IGD GTT register. Validate the no-preallocated-stolen-memory configuration separately.
3. **855GM/GME:** establish GTT backing/alias and stolen-memory/TSEG placement; obtain display register documentation for LVDS, pipe routing, cursor and vblank.
4. **865G/GV:** establish the same register and memory rules independently; resolve top-of-DRAM/TOUD handling and PCI allocation interactions.
5. **Common:** add pure geometry/PTE validation tests, failure-injection tests for map/unmap, and hardware tests on each chipset before enabling CPU drawing.
6. **Integration:** audit accelerant device probing, BAR selection, display mode setup, linear framebuffer setup, cursor hooks, power/reset and teardown. Gen2 PCI-ID recognition is not evidence that these paths work.

### Evidence boundary

Intel 810 PRM material supports the concept of a PTE-update alias for that chipset family. Intel 845G and 865G datasheets identify ATTBASE as the AGP aperture translation-table base, not the IGD internal GTT alias. Intel 855GM/865G datasheets and platform design guides are useful for functional capabilities, but the direct IGD programming reference needed to settle the outstanding PGTBL_CTL/alias/PTE details has not yet been located. Linux i8xx code and mailing-list investigations remain corroboration only.


## 830M: Freedesktop driver history and Gen2 GTT audit

The Freedesktop X.Org `xf86-video-intel` 2.1.0 release history records an
830M-specific change titled **"Disable non-working GTT decoding on i830, and
fix map/unmap of GTT"** (Eric Anholt). This is important negative evidence:
the mature userspace driver did not treat i830 GTT decoding as universally
reliable. The release also includes separate 830M display fixes, including
the requirement to have Pipe A active before lighting Pipe B for the first
time, and the need to start the plane/pipe/PLL during mode setting.

References:
- Freedesktop/X.Org driver 2.1.0 release announcement and commit summary:
  https://lwn.net/Articles/240586/
- Freedesktop mirrored release history:
  https://lists.debian.org/debian-x/2013/08/msg00564.html
- Freedesktop Intel driver manual, unified-memory and BIOS-preallocated
  graphics-memory description:
  https://cgit.freedesktop.org/xorg/driver/xf86-video-intel/tree/man/intel.man

### Consequences for Haiku

The Freedesktop history is a warning that one or more i830 GTT-decoding
paths were not reliable in that driver. The release summary alone does not
establish whether the disabled path was CPU aperture decoding, a particular
GTT mapping mode, or another decode mechanism; it must not be interpreted as
proof that all GTT PTE updates or graphics-aperture translation were disabled.
The exact patch must be inspected before translating this workaround into
Haiku behavior. It does not justify copying a generic later-generation GTT
path into 830M.

The current Haiku 8xx implementation has a specific address-role problem:
- `PGTBL_CTL` is read into `gtt_physical_base`.
- That value is mapped as ordinary physical memory at `gtt_base`.
- PTE updates are then written through `gtt_base`.
- If `PGTBL_CTL` reads zero, the code substitutes MMIO BAR + `0x10000`
  into the same field and later writes that value back to `PGTBL_CTL`.

Historical i830 AGP code instead reads the page-table base from
`PGETBL_CTL`, retains the MMIO register mapping, and performs PTE writes
through the MMIO PTE alias at `I810_PTE_BASE + entry * 4`. It explicitly
notes that i830 cannot check GTT entries because the table is read-only from
the software's perspective, and therefore callers must manage offsets.
This is implementation corroboration, not an Intel normative definition:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/%2B/linux-2.5.54/drivers/char/agp/intel-agp.c

The old code also documents that the 64 MiB aperture mode still requires a
128 KiB GTT backing table. Its i830 stolen-memory calculation reserves the
GTT table plus a 4 KiB BIOS popup area (132 KiB total), rather than deriving
the GTT storage size from the number of active aperture entries:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/bigeasy/linux-rt-history/%2B/587fbc64a06695c13c097b3e17b9a8c6b9125142/drivers/char/agp/agpgart_be.c

### 830M stolen-memory base

Linux's x86 early-memory code explicitly states that the 830/845/85x stolen
base is not available in a register and calculates it as
`TOM - TSEG_SIZE - stolen_size`. For 830M specifically:
- TOM is read from Device 0 `DRB3`, in 32 MiB units.
- TSEG enable and size are read from Device 0 `ESMRAMC`.
- 830M TSEG size is 512 KiB or 1 MiB when enabled.
- The 830M stolen base is therefore `DRB3 * 32 MiB - TSEG - GMS_size`.

Do not use the 865G `TOUD` method for 830M. The current Haiku GART code
decodes the GMS size but does not calculate or validate the physical stolen
base against TOM/TSEG. This remains a Gen2 implementation blocker.

References:
- Linux x86 early-quirks implementation:
  https://github.com/torvalds/linux/blob/master/arch/x86/kernel/early-quirks.c
- Linux i915 stolen-memory placement and GTT-overlap handling:
  https://android.googlesource.com/kernel/msm/+/3a9ea3d5335330e66dc313253c055442c9db7b8e/drivers/gpu/drm/i915/i915_gem_stolen.c

### PTE format and alias bounds: evidence limits

The historical i830 AGP implementation corroborates:
- 32-bit PTE writes;
- a PTE alias beginning at MMIO offset `0x10000`;
- entry offset `entry * 4`;
- a valid-bit PTE for ordinary mapped pages and a scratch-page PTE for
  unbound entries;
- no software readback of the GTT entries.

The Freedesktop 2.1.0 release record adds a warning about a non-working i830
GTT-decoding path, but the release summary does not define the scope of that
workaround. Neither it nor the historical AGP implementation establishes the
complete Intel 830M PTE field definition, the precise maximum alias decode
extent, or the exact `PGTBL_CTL` enable/address mask. Do not infer those
details from i810, i815, 845G, or later PRMs without matching 830M
documentation.

### Required 830M implementation actions

1. Split the current `gtt_physical_base` into separate backing-table physical
   address, MMIO PTE-alias virtual address, and alias length fields.
2. Do not program MMIO BAR + alias offset into `PGTBL_CTL`.
3. Do not map the PGTBL backing address and write PTEs directly through that
   mapping unless the 830M-specific Intel reference explicitly permits it.
4. Keep the questionable 830M GTT decode path fail-closed until the exact
   Freedesktop workaround and matching Intel decode definition are inspected.
   Do not disable all GTT translation or PTE updates based only on the release
   summary.
5. Preserve the 128 KiB GTT storage requirement in both 64 MiB and 128 MiB
   aperture modes, subject to Intel 830M primary-document confirmation.
6. Add checked stolen-base arithmetic using TOM, TSEG, and GMS; reject
   impossible or overlapping ranges and account for the GTT reservation.
7. Keep 830M CPU framebuffer rendering disabled until GTT mapping, PTE
   attributes, aperture coherency, linear scanout, and page lifecycle are
   validated. No GPU BLT/BCS drawing is part of this design.

Validation status: research/documentation-only update. No driver behavior,
build, unit test, emulator, or physical 830M validation was performed.


## 830M: Intel 82830M datasheet cross-check and implementation update

Primary document inspected: **Intel 830 Chipset Family: 82830 Graphics and
Memory Controller Hub (GMCH-M) Datasheet**, January 2002, Order Number
298338-003. This is an Intel-authored chipset datasheet (available copy:
https://e-nexty.dxp.nexty-ele.com/en/product_files/download?lc_code=ja&maker_code=INT&product_file_id=705503&product_id=2425659&product_part_number=82830MP).

Relevant normative details:

- Device 0 GCC1 is at PCI configuration offset 0x52. Bits 6:4 (GMS) select
  512 KiB, 1 MiB, or 8 MiB of pre-allocated main memory for the internal
  graphics device. Other encodings are reserved in this revision.
- The datasheet explicitly says TSEG is pre-allocated first and graphics
  memory after it. Its 64 MiB example with 512 KiB TSEG and 1 MiB graphics
  memory places TSEG at 0x03f80000-0x03ffffff and graphics memory at
  0x03e80000-0x03f7ffff.
- Device 0 ESMRAMC is at PCI configuration offset 0x91. Bit 0 enables TSEG;
  bit 1 selects 512 KiB versus 1 MiB.
- DRB0-DRB3 are at offsets 0x60-0x63. They describe cumulative SDRAM row
  boundaries in 32 MiB units. DRB3 is the final populated row boundary for
  this platform's four-row memory configuration; Intel specifies a 1 GiB
  maximum SDRAM size.
- Device 2 (IGD) exposes GMADR at config offset 0x10 (64 or 128 MiB aperture)
  and MMADR at offset 0x14 (512 KiB register window). The datasheet does not
  list a separate Device 2 GTT BAR.
- Device 0 ATTBASE at offset 0xb8 is the AGP Graphics Aperture Translation
  Table in main DRAM. Intel explicitly says ATTBASE is read-only when the
  830M/830MG internal graphics device is used. It is not the IGD's PGTBL_CTL
  and must not be substituted for the internal GTT backing address.
- The datasheet describes TSEG as top-of-physical-memory and says non-SMM
  accesses to enabled TSEG are invalid/forwarded to the hub interface. Never
  expose TSEG pages as general RAM or graphics pages.
- The datasheet says local graphics memory is no longer supported in this
  revision. Treat legacy GMS local-memory encoding as unsupported for this
  internal-graphics configuration.

The 830M stolen-base calculation is therefore grounded as:
`DRB3 * 32 MiB - (TSEG enabled ? TSEG size : 0) - GMS graphics size`.
The Linux early-quirks implementation independently uses this same
830M-specific rule. This is a placement calculation, not permission to map
the reserved range as ordinary RAM.

### GTT implementation change

The Haiku i830 path now:
- fixes the GTT allocation at 128 KiB even with the 64 MiB aperture;
- rejects a zero PGTBL_CTL backing address rather than writing the MMIO alias
  address back into PGTBL_CTL;
- uses the i830 MMIO PTE-update alias beginning at `MMIO + 0x10000`,
  bounded to the 128 KiB alias window, instead of CPU-writing the physical
  GTT backing table;
- avoids reading back the i830 PTE alias, consistent with the early i830
  AGP implementation's warning that software cannot read GTT entries;
- validates i830 GTT page offsets and 32-bit, page-aligned physical addresses
  before programming PTEs.

The alias, PGETBL_CTL address mask, and PTE valid-bit behavior are still
corroborated by early Linux i830 AGP code, not fully specified by this
datasheet. The exact Freedesktop/X.Org 2.1.0 change titled
"Disable non-working GTT decoding on i830, and fix map/unmap of GTT" remains
to be inspected at patch level before deciding whether any further workaround
is required. The release announcement alone does not identify the precise
decode path being disabled.

### Current completion boundary

This change corrects the i830 GTT access model in the Haiku AGP GART path.
It does **not** complete the i830 display driver. The following remain
unverified or unimplemented:
- the full IGD PGTBL_CTL and PTE definitions from an i830 graphics PRM;
- exact cache/coherency rules for CPU framebuffer access and page reuse;
- i830-specific primary-plane surface, pitch, tiling/linear, and scanout
  programming validation;
- full i830 modeset sequencing, including the Pipe A prerequisite for first
  Pipe B activation and plane/pipe/PLL startup;
- i830 hardware cursor runtime path and its physical-address/alignment rules;
- display synchronization, backlight policy, suspend/resume, and reset
  behavior;
- compile, unit-test, emulator, and physical-hardware validation.

No GPU BLT/BCS drawing is part of this implementation. CPU-only 2D remains
the required architecture, but the Gen2 CPU framebuffer gate must remain
closed until the outstanding memory and scanout requirements are proven.

Validation status: source changes committed; no build or hardware test has
been run in this environment.


### 830M display and cursor capabilities from Intel datasheet

The same Intel 298338-003 datasheet establishes the hardware capability boundary:
- Two display pipes are present. Analog output is restricted to Pipe A; DVO
  outputs may use Pipe A or Pipe B.
- Two hardware cursor planes are present. Each is normally 64x64, with a
  fixed top Z-order; the cursor can use legacy inversion or true-color alpha
  blending, and can be assigned to either pipe and switched between them.
- Cursor data can use a two-bit indexed format and a four-entry palette, or
  true-color format. Hotspot handling permits negative/out-of-range XY
  offsets with clipping.
- A separate popup/icon plane exists, but it is not a normal desktop cursor
  requirement and has different format limitations.

The Freedesktop 2.1.0 release announcement independently records three
830M-specific modeset behaviors: Pipe A must be active before Pipe B is lit
for the first time; plane/pipe/PLL startup belongs in mode setting; and the
legacy backlight path follows the BIOS configuration. These are driver
workarounds, not register-level Intel definitions.

Haiku currently has only dormant i830 cursor capability metadata; the
runtime cursor entry points remain unsupported for i830. Do not enable them
until the exact cursor A/B register blocks, base-address alignment, image
layout, position/hotspot encoding, pipe switching, and safe disable/latch
sequence are established from the i830 graphics programming reference.
Likewise, generic pipe offsets are not proof that the i830 modeset sequence
is correct. The public chipset datasheet describes capabilities but does not
supply the full IGD register programming sequences required for a safe
accelerant implementation.
