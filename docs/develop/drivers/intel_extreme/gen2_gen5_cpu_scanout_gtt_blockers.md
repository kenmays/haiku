Gen2–Gen5 CPU scanout and GTT qualification
==============================================

Status
------

This document records the blockers found while preparing the CPU-only 2D
raster path for Intel Gen2 through Gen5. Current source status: Gen4 is
conditionally enabled; Gen5 Iron Lake CPU raster is fail-closed on desktop
and mobile. The source retains the UC-aperture and live-plane checks, but now
requires an authoritative Intel global SNBT PTE policy before admission. The
reviewed public Iron Lake PRM volumes delegate those PTE fields to a separate
SNBT Range chapter that has not been located. Mobile additionally needs
VT-d-aware GPU-idle-before-GTT-unbind handling. Gen2/Gen3 remain fail-closed.
No Gen4 or Gen5 hardware qualification is claimed.
A framebuffer aperture mapping alone is not sufficient evidence that CPU
writes are coherent with display scanout.

The generation-specific notes below preserve the investigation history.
Older investigation notes that describe a guarded Iron Lake desktop path are
superseded by the current fail-closed SNBT-authority gate. Neither desktop nor
mobile Iron Lake is currently admitted for CPU raster.

Relevant Haiku implementation
------------------------------

* `src/add-ons/accelerants/intel_extreme/engine.cpp`
  * `cpu_framebuffer_is_valid()` keeps Gen2, Gen3, and Iron Lake mobile
    excluded. Gen4 requires WC + flush-page + allocation + plane checks.
    Iron Lake is currently excluded pending authoritative global SNBT PTE
    semantics; the UC aperture, flush page, and plane checks are necessary but
    not sufficient for admission.
  * The legacy linear-plane validator covers Gen4 965/G45, Sandy Bridge,
    Ivy Bridge, and ValleyView.
  * The Haswell CPU raster surface validator checks dimensions, pitch,
    format, and address bounds, but it does not establish platform GTT
    cacheability or display-plane coherency.
* `src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp`
  * The driver maps the GART aperture and publishes its base and size.
  * The shared framebuffer address is derived from this aperture.
* `src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`
  * The aperture is mapped write-combined only on generations where the
    legacy GTT path is qualified for it; Gen2 is deliberately mapped without
    WC, and failed WC mappings are reported as non-WC to the accelerant.
  * GTT entries are programmed in `set_gtt_entry()`.
  * The GMCH MMIO base is byte-addressed; `registers` is now a byte pointer
    so register offsets such as PGETBL_CTL and the i830 DRAM Channel Type
    register are not accidentally scaled by four during pointer arithmetic.
  * Gen4 leaves GTT PTE mapping-type bits clear, which the 965 PRM defines
    as non-snooped main memory. Gen5 shares the same writer but still needs
    its own PRM confirmation. Gen6+ explicitly sets a cache-control field.
* `docs/develop/busses/agp_gart/ReadMe.rst`
  * Describes the GART as a shared CPU/GPU address translation mechanism,
    not a guarantee of cache coherence.

GART rollback regression coverage
----------------------------------

The GART test harness now injects both a second-page bind failure and a
second-page get_memory_map() failure after the first page has been installed.
For each path it also injects failures in rollback, DeleteMemory cleanup, and
the first aperture teardown attempt, then verifies that teardown can be
retried after fault injection is disabled. The test keeps caller-owned backing
buffers alive until the retry completes. The harness also validates its
aperture allocation and uses page-aligned test buffers with an aperture-sized
backing allocation. These are source-level regression cases; they have not
yet been compiled or executed in a Haiku test environment.

Hardware distinctions
---------------------

Gen2 (830/845/855/865)
~~~~~~~~~~~~~~~~~~~~~

The 830/845 group has a distinct stolen-memory configuration path and local
memory possibility. Haiku now derives the i830 local-memory reservation from
the DRAM Channel Type register at 0x3010: the DDT field selects 0/16/32/64 MB
per channel and the ND field selects one or two channels, matching the
maintained Linux Intel GTT implementation. Unknown/zero local-memory sizes
remain rejected instead of assuming the default 1 MB system-memory region.
This resolves the reservation-size calculation, but does not establish a
safe CPU cache policy or Gen2 scanout path. The 855GM
datasheet documents ATTBASE and the aperture address translation table, but
does not provide the full GTT PTE mapping-type bit definition needed to
qualify CPU coherency.

Linux's maintained Intel GTT driver explicitly reports write-combined aperture
mapping as unsupported for Gen2 (`intel_gtt_can_wc()` returns false for
Generations 1 and 2). Haiku now maps the Gen2 aperture without
`B_WRITE_COMBINING_MEMORY` and publishes the mapping as non-WC. Since the CPU
raster engine requires a confirmed WC mapping, this keeps Gen2 CPU raster
disabled rather than relying on an unsupported memory attribute. A separate
safe Gen2 CPU mapping/cache policy is still required before software raster
can be enabled on the aperture.

The 855/865 group uses the legacy GTT entry format in `set_gtt_entry()`.
Before enabling CPU rendering, determine from each supported GMCH datasheet
the aperture mapping attributes, GTT PTE valid/cache bits, stolen-memory
layout, and whether the selected framebuffer pages can be safely written
through the CPU aperture. Linux's i830 chipset-flush implementation also
shows that a local CPU `wbinvd` plus a GTT readback is not the complete
Gen2 sequence: it flushes CPU write buffers on all CPUs and requests a
GMCH-side flush through the legacy HIC register, polling for completion.
The Linux source itself notes that the HIC behavior was documented only for
855GM and merely observed to work on 845G. Haiku must not copy this sequence
to 830/865 without chipset-specific Intel confirmation and an SMP-safe Haiku
mechanism. The 855GM datasheet's AGPCTRL GTLB enable/flush control is a
separate mechanism and should not be confused with the HIC/write-buffer
flush.

### Follow-up Intel register audit (2026-12-18)

The primary 855GM/855GME GMCH datasheet (document 252615-005, April 2005)
was checked directly for the legacy Linux HIC flush claim. It documents
**SHIC** (Secondary Host Interface Control) at PCI configuration offset
0x74-0x77, and its bit definitions concern FSB power management. It does
not document an `I830_HIC` register at MMIO offset 0x70 or the bit-31
write-buffer-flush operation used by Linux's legacy AGP driver.
The Linux change itself explicitly says that the magic bit was documented
only for 855GM and that 845G operation was an observed result. Therefore
this is not sufficient Intel documentation to implement a reliable HIC
flush in Haiku, even for 855GM, without a more specific Intel register
reference or errata document. Do not confuse PCI SHIC 0x74 with the
undocumented MMIO `I830_HIC` 0x70.

The same Intel datasheet states that AGP PIPE#/SBA transactions to DDR
are not snooped on the host bus and are not coherent with processor caches,
while PCI FRAME# transactions are snooped. This confirms that transaction
semantics matter; it does not define a CPU graphics-aperture cache policy
or make the undocumented HIC sequence safe.

The 855GM ATTBASE register is documented at PCI configuration offset
0xB8-0xBB, points to a translation table in main DDR, and requires a
4-KB-aligned base. The datasheet does not specify the individual GTT PTE
valid/cache attribute bit layout in the sections reviewed. The 845G
datasheet likewise documents ATTBASE and says it must only be modified
when GTLB is disabled, but does not provide the missing CPU-aperture
coherency contract.

**Revised implementation decision:** do not add the Linux HIC bit-31 write
to Haiku based solely on the Linux source. The current `intel_flush_tlbs()`
fallback executes `wbinvd` only on the calling CPU and does not perform a
GMCH flush; it is not a valid Gen2 CPU-scanout coherency implementation.
Gen2 CPU raster remains disabled. A safe implementation requires (a) an
Intel-backed register definition/sequence for the specific GMCH, (b) a
Haiku SMP rendezvous primitive with verified calling-context constraints,
and (c) a flush callback capable of reporting timeout/failure so the GART
manager can retain backing pages instead of freeing them.

Until those three requirements are met, do not advertise the Gen2 flush
path as coherent or use it to authorize framebuffer page reuse after
unbinding. Existing non-CPU-rendering GART users retain their historical
behavior, but Gen2 CPU scanout must remain gated off.

Gen3 (915/945/G33/Pineview)
~~~~~~~~~~~~~~~~~~~~~~~~~~

Gen3 is not one GTT PTE format or one GTT BAR layout. Linux's maintained
Intel AGP/GTT driver selects the 32-bit i830-format writer for 915/945, but
selects the i965-format writer for G33 and Pineview. The latter encodes
physical address bits 35:32 in PTE bits 7:4. Haiku now applies that high
address encoding only to G33/Pineview and leaves 915/945 on the 32-bit path.

The same Linux driver identifies the Gen3 GTT modification window as PCI
BAR3 (I915_PTE_BAR), rather than a fixed offset from the MMIO BAR. Haiku now
uses the enumerated BAR3 for all Gen3 chipsets and rejects an unassigned BAR.
The previous implementation used BAR3 only for 915 and guessed MMIO + 2 MB
for 945/G33/Pineview. This fixes a second address-translation risk.

The GART now also rejects unaligned GTT offsets/pages and physical
addresses wider than the selected chipset PTE format (32, 36, 39, or 40
bits, according to the current writer). Bind/unbind failures are propagated
instead of silently reporting success after a truncated PTE write.

These changes correct GTT programming, but do not yet qualify Gen3 CPU
scanout. The 915/945 documentation describes a write-combining graphics
aperture and GTT-backed system-memory mapping. That is not proof that every
GTT PTE cache mode or physical page arrangement is coherent for CPU writes.
The Gen3 scanout path still needs chipset-specific plane readback validation
and a fully verified chipset flush/invalidation sequence.
The GART maps and uses a firmware-configured IFPADDR flush page for
915/945, G33/Pineview, 965/G45, and Ironlake when one is already enabled.
For Gen4, Haiku now also allocates a locked uncached flush page when firmware
has not configured IFPADDR, programs the high dword before the enable-bearing
low dword, verifies readback, and conditionally restores the original values
during teardown. Gen4 CPU raster is therefore conditionally admitted when
the aperture is actually write-combined and the live plane validator passes.
The 915/945 and G33/Pineview paths remain fail-closed pending their plane and
flush-resource qualifications. Ironlake has its own plane validator but
remains excluded by the unresolved global SNBT PTE policy and VT-d ordering.
The Gen2 HIC sequence is separate and also remains open.

Gen3 and Gen4 tiled objects can involve physical-page-dependent swizzling.
The CPU renderer must therefore require an untiled/linear display surface and
must not assume that an aperture mapping automatically detiles tiled memory.

Gen4 (965/G35/G45)
~~~~~~~~~~~~~~~~~~

The 965 display register model exposes a primary-plane linear-offset register
(`DSPALINOFF`), stride, surface base, and tiled offset. The PRM documents
these as distinct programming fields. The branch's validator reads back the
plane control, linear offset, stride, and surface base, rejects tiled modes,
and checks the complete fetched rectangle rather than merely checking that
the starting offset lies within the allocation.

The Haiku branch now validates the Gen4 A/B primary planes using the live
control, surface, stride, and linear-offset registers. The validator also
checks the complete display fetch rectangle against pitch and allocation
bounds. Gen4 framebuffers are allocated outside BIOS-reserved stolen memory
so that the GART installs the driver's known PTE mapping policy. The Gen4 CPU path is admitted only when the kernel successfully maps the
aperture write-combined, an IFPADDR flush page is mapped uncached, and the
live plane readback confirms linear scanout. If firmware has not enabled
IFPADDR, the GART now creates a locked, uncached, one-page kernel area,
obtains its physical address, verifies page alignment and the 36-bit address
limit, programs the I965_IFPADDR high dword before the low dword/enable bit,
and verifies the register readback. The GART remembers the original disabled
register values and restores them before releasing the page, but only if the
register still points to the page it allocated. If allocation, address
validation, programming, or readback fails, the flush-page capability is not
published and Gen4 CPU raster remains disabled. GTT updates issue the
ordered flush-page write when the resource is available. This removes the
firmware-enabled-only limitation without claiming physical qualification.

The 965 PRM's GTT PTE definition assigns mapping type 00 to non-snooped main
memory and type 11 to cacheable main memory with processor-bus snooping.
Haiku's Gen4 PTE writer leaves bits 2:1 clear, while the CPU aperture is
explicitly write-combined. The implementation therefore avoids CPU cache
lines for these framebuffer accesses. The GTTADDR alias offset is chipset
specific: Linux's i965 GTT setup uses MMIO + 512 KB for 965, while G4x and
Ironlake use MMIO + 2 MB. Haiku now follows those distinct offsets. For linear scanout, the
965/G35 and G45 DSPASURF documentation specifies a 128 KB-aligned surface
base. The accelerant now requests 128 KB alignment from the GART allocator
for these Gen4 framebuffer allocations, and the CPU raster validator rejects
a misaligned live surface. Linux i915 has a per-device relaxation to 4 KB for
later i965-family variants; Haiku keeps the stricter PRM-derived alignment
until each PCI ID's exact register revision/errata is reconciled.
This remains subject to physical hardware qualification; the PRM's PTE
definition does not replace testing on each supported chipset revision.

Gen5 (Iron Lake)
~~~~~~~~~~~~~~~~

Iron Lake is represented separately as Gen5 and uses a CPU/PCH-split display
register layout. The CPU display PRM has now been inspected and a dedicated
primary-plane validator is integrated. It checks active primary planes,
linear mode, pixel format, surface base, stride, panning offset, the complete
fetched rectangle, and the DevILK-required Trickle_Feed_Enable bit. It also
enforces 4KB surface alignment and a 64-byte-aligned stride no larger than
32KB. These checks qualify only the display-plane register state; they do
not qualify CPU writes through the aperture.

The GTT implementation uses the checked i965-style 36-bit address-extension
encoder for Iron Lake. It deliberately does not set cacheability or snoop
bits. The exact Iron Lake global SNBT PTE definition remains a hard blocker:
Volume 1 Part 1 directs readers to the separate "SNBT Range" chapter, while
the inspected public Volume 1 Parts 1, 2, and 3 do not provide that global
PTE layout. The Part 2 PPGTT entry table is project-specific to DevCTG and
must not be copied into the Iron Lake global SNBT writer.

The direct Intel PRM copy, document IHD_OS_V1Pt1_3_10 (March 2010),
section 6.7, page 107, independently confirms the limitation: it describes
the global SNBT and says it must be programmed through SNBTADR, then
explicitly sends the reader to the separate SNBT Range chapter for PTE bit
definitions. The earlier February 2010 PRM copy, section 7.7, page 119,
contains the same cross-reference. These are authoritative confirmation that
the inspected core volume does not define the PTE fields; they are not a
license to infer the missing fields from the 965 PRM or a Linux implementation.
References:

* Intel, *Intel HD Graphics Open Source PRM*, Volume 1 Part 1, March 2010,
  IHD_OS_V1Pt1_3_10, section 6.7, p. 107:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part1r2.pdf
* Intel, *Intel HD Graphics Open Source PRM*, Volume 1 Part 1, February 2010,
  IHD-OS022910-R1V1PT1, section 7.7, p. 119:
  https://www.x.org/docs/intel/HD/IHD_OS_Vol_1_Part1_BJS.pdf

Volume 1 Part 2 section 3.3.1 also states that CPU accesses to graphics
memory are not snooped after GTT translation and warns that cacheable GTT
pages are not coherent with CPU cache state. The 965 mapping-type encoding
is not evidence for Iron Lake SNBT semantics. The current source therefore
uses an explicitly uncached CPU aperture for Iron Lake rather than assuming
that the 965 cacheability bits apply. This UC mapping is a conservative
CPU-side policy, not proof of the Iron Lake global SNBT PTE definition;
CPU raster admission remains disabled pending authoritative SNBT Range
documentation and physical validation.

Iron Lake has an additional teardown gate. Linux i915 contains an
Ironlake-M-specific GPU-idle workaround for GTT unmapping when VT-d is active.
Haiku does not currently have an equivalent verified IOMMU-state query and
ordering protocol. Do not enable WC, change live GTT mappings, or release
GPU-visible allocations on the assumption that ordinary CPU unmap is
sufficient.

The Iron Lake global GTT PTE writer is corroborated by upstream Linux
i915's dedicated Iron Lake GTT driver: it uses the i965-format 36-bit address
extension and the common i965 PTE writer, which sets the valid bit and only
adds the legacy system-cached flag when explicitly requested. The Iron Lake
PRM still delegates the authoritative global SNBT PTE bit layout to the
separate SNBT Range chapter, which is not present in the inspected public
manual set. Therefore this upstream implementation is useful corroboration,
not a replacement for Intel's PTE authority. Haiku retains the valid-only,
non-cache-requesting entry policy and does not copy Gen4's PTE mapping bits.

The CPU aperture policy is now changed for Iron Lake: it is explicitly mapped
uncached, and the mapping attribute is propagated to the accelerant. This
avoids depending on WC buffers or CPU cache eviction for CPU writes through
the non-snooped GTT aperture. Firmware-configured IFPADDR values are now
validated before mapping: 915/945-style addresses must be page-aligned and
fit in 32 bits, while i965/G4x/Iron Lake addresses must be page-aligned and
fit in 36 bits. Invalid enabled firmware addresses fail closed rather than
being mapped with truncated or reserved high address bits. The GTT PTE test
covers the 32-bit and 36-bit flush-page address limits. The CPU raster gate now rejects both Iron Lake desktop and mobile until an
authoritative global SNBT PTE policy is available. The uncached mapping,
chipset flush-page capability, and primary-plane linear/trickle-feed checks
remain prerequisites but cannot substitute for the missing PTE definition.
Mobile additionally remains blocked by its VT-d-dependent
idle-before-GTT-unbind workaround. No Iron Lake CPU raster enablement is
claimed.

The Iron Lake command ring is still not qualified for reclamation. Its PRM
requires ring pages to be Main Memory (uncached) and translated through the
global GTT. Haiku disables the ring and retains its backing allocation, but
does not yet implement a verified Render-CS Stop-Rings/Rings-Idle handshake.
The render MI_MODE register definition has not been located in the Iron Lake
manual set. Volume 1 Part 3's INSTPM Sync Flush note refers to Stop Rings and
Rings Idle in MI_MODE, but the same volume does not provide the render
MI_MODE register's address and field definition. A later Ivy Bridge PRM does
define a render MI_MODE register and its Stop Rings/Rings Idle bits, but that
Gen7 definition is not authority for Iron Lake and must not be transplanted
without an Iron Lake-specific register/errata match. The VCS and BCS MI_MODE
registers are different engines and are not valid substitutes.

Memory/cache-coherency blocker
------------------------------

The current aperture mapping tries write-combining first and falls back to a
default mapping. The fallback must not be treated as equivalent for the
raster engine without confirming its cache attributes. Likewise,
`sfence` in the accelerant orders CPU stores; it does not invalidate or
synchronize arbitrary CPU cache lines with a non-snooping graphics-memory
path.

Intel Sandy Bridge PRM memory-addressing documentation states that CPU
accesses to graphics memory are not snooped on the front-side bus after GTT
translation, and warns that cacheable GTT mappings are not coherent with the
CPU cache. This establishes why GTT PTE cache policy and CPU aperture memory
type must be validated together, rather than assuming that a write-combining
CPU mapping alone solves coherency.

Remaining implementation requirements before enabling Gen2, Gen3, or Gen5
------------------------------------------------------------------

1. Gen2/Gen3: document the exact GTT PTE bit layout and cache policy for
   each chipset family from its official Intel PRM/datasheet.
2. Gen5: confirm Ironlake PTE mapping semantics and display coherency from
   its own PRM; qualify VT-d-safe GTT unmapping/idle behavior.
3. Ensure the CPU aperture mapping mode is known. Do not silently accept the
   default-cache fallback for the CPU raster path unless its behavior is
   explicitly qualified.
4. Determine whether GTT PTEs are cacheable, uncached, or write-combining
   and ensure that CPU mapping attributes are compatible.
5. Reject tiled scanout and any mapping requiring fence detiling or swizzle
   correction. Do not try to repair tiled CPU access implicitly.
6. Read back the actual active primary-plane programming and validate pixel
   format, pitch, surface base, linear offset, and the complete fetch extent.
7. Check overflow-safe bounds against the aperture mapping and the active
   framebuffer allocation.
8. Add pure unit tests for every validator, including final-row overflow,
   pitch overflow, tiled surfaces, mismatched base/stride/format, and
   inactive-plane handling.
9. Run the accelerant tests and a full Haiku build, then verify with physical
   hardware. A successful unit test does not qualify cache coherency.

References
----------

* Intel Sandy Bridge Graphics PRM, Volume 1, Graphics Memory Addressing
  Overview, section 4.3.1. The official PRM copy currently indexed at:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/snb/snb_ihd_os_vol1_part2.pdf
* Intel 965 Express Chipset PRM, Volume 1, display register map, including
  DSPACNTR, DSPALINOFF, DSPASTRIDE, DSPASURF, and DSPATILEOFF:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/g35/965_g35_vol_1_graphics_core_0.pdf
* Intel 855GM/855GME GMCH Datasheet, system address map and graphics
  aperture/GTT descriptions:
  https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf
* Intel 915G/915GM/945G/945GM DVMT 3.0 white paper, graphics aperture and
  GTT overview:
  https://auth.vgamuseum.info/index.php/charts/shaders/item/download/1351_41a3f6868a21e93b722a1dcf3451e514
* Linux i915 documentation, GTT fences and swizzling:
  https://docs.kernel.org/gpu/i915.html
* Linux Intel AGP/GTT implementation, including the i830 versus i965
  PTE writer split for 915/945 versus G33/Pineview and the Gen2 chipset
  flush sequence:
  https://github.com/torvalds/linux/blob/master/drivers/char/agp/intel-gtt.c

The Linux documentation is used as an implementation cross-check, not as a
substitute for the Intel PRMs. Mesa Crocus is relevant to Gen4–Gen7 command
and buffer-management distinctions, but its GPU rendering path is not to be
ported into Haiku's CPU-only 2D renderer. Mesa Iris is not a Gen2–Gen5
hardware reference.


Additional Intel documentation findings (2026-12-17)
-----------------------------------------------------

The Gen2 and Gen3 cache-policy review must distinguish the transaction path
and the chipset generation instead of applying one generic "AGP aperture"
rule.

* The Intel 855GM/855GME Platform Design Guide states that PCI-semantic
  (FRAME#-initiated) DRAM accesses are snooped, while AGP-semantic PIPE#/SBA
  traffic to DRAM is not snooped on the processor system bus and is not
  coherent with CPU caches. This is an explicit warning against treating
  every path to graphics DRAM as cache coherent. It does not, by itself,
  prove that CPU loads/stores through the internal graphics aperture use the
  same transaction semantics; that must be established from the GMCH
  address-decode and aperture sections before selecting a CPU mapping policy.
  Official Intel document:
  https://www.intel.com/content/dam/doc/design-guide/855gm-855gme-chipset-platform-design-guide.pdf

* The 855GM/855GME datasheet confirms the integrated graphics controller,
  graphics aperture, translation table, and hardware BLT engine. The existence
  of a hardware BLT engine is not a requirement for the selected Haiku design:
  this project intentionally uses CPU raster operations. The datasheet's
  graphics feature list does not establish that arbitrary CPU stores through
  the aperture are safe or coherent.
  Official Intel document:
  https://www.intel.com/content/dam/doc/datasheet/855gm-gme-chipset-graphics-memory-controller-hub-datasheet.pdf

* The Intel 915G/915GV/915GL/915P/915PL/910GL datasheet describes GMADR as
  the graphics memory aperture, GTTADR as the GTT programming range, and
  states that the memory range allocated through the GTT is prefetchable to
  apply the processor's USWC attribute. This is useful evidence for the
  915-family CPU aperture policy. It must not be generalized automatically
  to 945, G33, or Pineview without checking their own chipset documentation
  and errata.
  Datasheet copy used for this review:
  https://datasheet.octopart.com/NG82915GL-Intel-datasheet-180114433.pdf

Consequences for implementation
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

1. Gen2 must be reviewed against the internal graphics aperture transaction
   path, not inferred from AGP PIPE#/SBA behavior alone. The Linux Gen2 WC
   restriction remains a conservative implementation constraint until
   Haiku can establish a documented alternative mapping and complete HIC
   flush protocol. Do not enable the CPU path merely because a datasheet
   advertises 2D BLTs.
2. Gen3 915 has stronger documentation for a prefetchable USWC aperture.
   The next implementation step is still not to enable the raster engine:
   verify the precise CPU mapping API semantics, GTT PTE format, chipset
   flush-page requirements, primary-plane register layout, and final scanout
   bounds. Confirm 945/G33/Pineview independently.
3. Gen4 remains the best candidate for the first fully qualified legacy CPU
   scanout implementation, but firmware-dependent flush-page availability
   still prevents universal support.
4. Gen5 remains blocked on Ironlake-specific cache policy and VT-d
   qualification. A platform with unknown IOMMU state must not be treated as
   equivalent to the no-VT-d case.
5. These documentation findings do not change the fail-closed allowlist in
   engine.cpp. No additional generation is enabled by this documentation-only
   review.

This document records implementation status, not a claim of successful
hardware qualification. Completion requires a full Haiku build, the actual
accelerant test target, and representative physical hardware tests.


Gen4/Gen5 focused review (2026-12-17)
-------------------------------------

The review was narrowed to the 965/G35/G45 (Gen4) and Iron Lake (Gen5)
paths. This section distinguishes what is now supported by primary Intel
documentation from what remains an implementation or platform blocker.

Gen4 (965/G35/G45)
~~~~~~~~~~~~~~~~~~

The existing Gen4 CPU path is intentionally conditional, not universal:

* intel_gart.cpp requests a write-combining aperture mapping and publishes
  that fact. If the WC mapping fails and the mapper falls back to its default
  memory type, aperture_write_combining is cleared. The CPU raster engine
  rejects that fallback.
* The Gen4 PTE writer uses the i965 extended physical-address encoding and
  leaves PTE mapping-type bits 2:1 clear. The 965 PRM describes the PTE
  mapping-type field; the selected non-snooped-main-memory mapping must remain
  paired with the explicitly WC CPU aperture. Do not substitute a cacheable
  mapping or infer CPU-cache coherence from sfence.
* The Gen4 accelerant path requires the GTT chipset flush-page capability,
  a non-reserved framebuffer allocation, a 128 KB-aligned surface, and
  readback validation of active A/B primary planes. The validator checks
  linear mode, format, stride, base, linear offset, visible rectangle, and
  final fetched byte.
* The GART reuses a valid firmware-enabled IFPADDR page. If IFPADDR is
  disabled, Gen4/G4x and Iron Lake now attempt to allocate a kernel-owned,
  uncached page and program I965_IFPADDR with readback verification. If that
  attempt fails, the CPU raster path stays disabled. Existing enabled firmware
  mappings are not overwritten.

The G45 PRM explicitly separates DSPALINOFF (0x70184) from DSPATILEOFF
(0x701A4), and documents that the linear offset is used only for linear
surfaces. The existing Gen4 readback uses INTEL_DISPLAY_A_BASE, which aliases
the linear-offset register on this display generation; it must not read
DSPATILEOFF for linear panning. The live surface base alignment is also
documented as 128 KB for linear memory. These facts support the current
Gen4 register selection and alignment check.

Gen5 (Iron Lake)
~~~~~~~~~~~~~~~~

Intel's official Iron Lake Open Source PRM is now included in the review.
Volume 1 Part 1 identifies the 2010 Core processor family / Iron Lake device
tags and describes its global graphics translation table as the SNBT. It
states that the SNBT/PPSNBT are memory-resident arrays of 32-bit PTEs, that
the tables reside in unsnooped system memory, and that PTEs map logical
graphics addresses to physical memory addresses and, in some cases, snooped
system-memory PCI addresses. It directs readers to the SNBT Range register
chapter for the exact PTE field definition. This is useful Gen5-specific
confirmation of the table model, but Volume 1 Part 1 alone does not establish
the exact PTE mapping-type value for the CPU aperture. The Iron Lake Volume 1
Part 3 memory-interface chapter and chipset-specific SNBT Range definition
must be checked before enabling CPU raster.

The Gen5 implementation currently shares the legacy extended-address PTE
writer with Gen4 (physical address bits 35:32 are encoded in bits 7:4).
Linux i915 uses the corresponding i965-format writer for Iron Lake and
defaults to a valid-only PTE unless a cached mapping is explicitly requested.
That cross-check is not a replacement for the Iron Lake SNBT Range definition;
do not infer the exact cacheability field semantics from the Gen4 PRM.

Iron Lake's display architecture is PCH-split. The Intel PRM publishes
separate CPU-display and PCH-display register volumes. Although the current
mode-setting code routes Iron Lake through the legacy DSPx programming
branch, the CPU raster allowlist deliberately does not include
INTEL_GROUP_ILK. There is not yet a Gen5-specific live-plane validator
proving that the register block being read is the active CPU display plane
and that all relevant primary planes are linear, correctly formatted, and
bounded. Do not simply add Iron Lake to gen4plus_scanout_is_linear() based on
register offset similarity.

The VT-d issue is independently material. The maintained Linux AGP/GTT code
contains an Iron Lake mobile-specific workaround: when the Iron Lake-M
graphics device is mapped by the Intel IOMMU, it idles the GPU before GTT
unmapping. This is not a general rule for every Iron Lake desktop/mobile
configuration, and Haiku's current GART code has no IOMMU mapping-state query
or equivalent GPU-idle-before-unmap operation. A platform whose IOMMU state
is unknown cannot safely be treated as the no-VT-d case. Until Haiku can
reliably detect the affected Iron Lake-M + IOMMU condition and implement the
required idle ordering, keep Gen5 CPU raster disabled and avoid introducing
live GTT unmapping assumptions.

Implementation decisions
~~~~~~~~~~~~~~~~~~~~~~~~

1. Keep Gen4 enabled only under the existing WC + flush-page + allocation +
   plane-readback gates. Do not broaden Gen4 support to G33 or other display
   layouts through a generation-number test.
2. Do not add Gen5 to the CPU raster allowlist yet. The missing proof is
   specifically Iron Lake SNBT PTE mapping semantics, active PCH/CPU primary
   plane register mapping and readback, and safe VT-d-aware GTT unmapping.
3. The current replacement IFPADDR backing page is allocated as a locked,
   uncached kernel area, which reserves the page through the VM area manager.
   Preserve that ownership model; do not substitute an unreserved physical
   address. Teardown must restore and verify the original IFPADDR value before
   releasing the backing area.
4. A local sfence orders CPU stores but does not replace the chipset GTT
   flush-page operation, flush CPU cache lines, or idle the GPU for the
   Iron Lake VT-d workaround.
5. Gen4 physical qualification and all Gen5 enablement still require a full
   Haiku build, execution of the repository accelerant tests, and hardware
   testing. No such build or hardware qualification is claimed by this review.

Additional primary references
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

* Intel, Intel HD Graphics Open Source PRM for 2010 Intel Core Processor
  Family (Formerly Iron Lake), official Intel developer-reference index:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2010.html
* Intel Iron Lake PRM, Volume 1 Part 1, Graphics Core, document
  IHD_OS_V1Pt1_3_10 (March 2010), official PDF:
  https://cdrdv2-public.intel.com/690951/ilk-ihd-os-vol1-part1r2.pdf
* Intel Iron Lake PRM, Volume 1 Part 3, Graphics Core - Memory Interface and
  Commands for the Render Engine (linked from the official index above):
  https://cdrdv2-public.intel.com/690953/ilk-ihd-os-vol1-part3r2.pdf
* Intel Iron Lake PRM, Volume 3 Part 2, Display Registers - CPU Registers,
  and Volume 3 Part 3, PCH Display Registers (both linked from the official
  index above). The separate volumes must be used to establish which display
  register bank is authoritative for each active pipe.
* Intel 965/G35/G45 PRM display-register definitions for DSPALINOFF,
  DSPASURF, and DSPATILEOFF:
  https://cdrdv2-public.intel.com/691013/g45_vol_3_register_0_0.pdf
* Linux Intel AGP/GTT implementation and Iron Lake-M VT-d workaround:
  https://github.com/torvalds/linux/blob/master/drivers/char/agp/intel-gtt.c


Follow-up: Iron Lake aperture mapping and display-engine split (2026-12-17)
----------------------------------------------------------------------------

A conservative implementation change now disables write-combining aperture
mapping for every Iron Lake device, not only devices known to be IOMMU-mapped.
The Linux AGP/GTT implementation only disables WC for the affected Iron Lake
D/M device when the Intel IOMMU reports that the graphics device is mapped.
Haiku does not currently expose an equivalent query at this driver layer, so
assuming that VT-d is absent would be unsafe. Disabling WC for all Gen5 is a
conservative compatibility tradeoff; it does not enable or otherwise change
the CPU raster allowlist. The existing Gen5 CPU raster path remains disabled.

The official Iron Lake Volume 3 Part 3 (PCH Display Registers) clarifies an
important architectural point: the CPU display engine contains the display
pipes and planes, while the PCH display engine contains most port functions
and the PCH transcoders. The PCH volume's display diagram explicitly shows
this split and directs readers to the CPU Display Registers volume for the
mode-set sequence. Therefore, the future Iron Lake CPU scanout validator must
read primary-plane state from the CPU Display Registers volume (Volume 3 Part
2); it must not search for primary-plane surface/stride registers in the PCH
volume. The PCH volume remains relevant for port, transcoder, FDI receiver,
backlight, and output-path validation, not for the CPU plane's surface state.

The Iron Lake Volume 1 Part 2 PPGTT PTE definition is not sufficient to prove
the global SNBT/GTT PTE format used by Haiku's aperture. It documents a
PPGTT entry with address-extension, GFDT, cacheability-control, and valid
fields, but PPGTT is not the same table as the global SNBT described in Volume
1 Part 1. Do not copy the PPGTT cacheability bits into the global GTT writer.
The exact global SNBT Range register/PTE definition remains a required
primary-source lookup. This distinction prevents a false claim that the
current Gen4-style mapping-type encoding has been proven for Iron Lake.

References added:

* Intel Iron Lake PRM Volume 3 Part 3, PCH Display Registers, Doc Ref
  IHD_OS_V3Pt3_3_10, especially the display diagram and CPU/PCH engine split,
  pp. 6-8:
  https://cdrdv2-public.intel.com/690960/ilk-ihd-os-vol3-part3r2.pdf
* Intel Iron Lake PRM Volume 1 Part 2, Graphics Core - MMIO, Media Registers
  and Programming Environment, section 1.3.2 PPGTT Table Entries, p. 14:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part2r2.pdf
* Intel official Iron Lake PRM index, listing the separate CPU Display
  Registers and PCH Display Registers volumes:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2010.html
* Linux Intel AGP/GTT code, needs_ilk_vtd_wa() and intel_gtt_can_wc():
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/mark/linux/+/refs/heads/tracing/fixes/drivers/char/agp/intel-gtt.c


Gen4 flush-page provisioning implementation (2026-12-17)
---------------------------------------------------------

The GART no longer depends exclusively on firmware to enable IFPADDR for
965/G35/G45 and Iron Lake. When IFPADDR is disabled, it attempts to allocate
a one-page, fully locked, uncached kernel area. The returned physical page is
validated for 4 KB alignment and a 36-bit address range before the I965
IFPADDR high and low dwords are programmed. The enable bit is written last,
and both dwords are read back before the new page is published to the
accelerant. The original register values are saved; teardown restores them
before freeing the area only if the register still contains the exact address
programmed by this driver. Existing enabled firmware pages are reused and
not overwritten.

This implementation removes the previously identified firmware-disabled
IFPADDR blocker in the common 965/G4x case, subject to runtime allocation and
register verification. It also provides the same chipset flush page for
Iron Lake GART maintenance, but does not qualify Iron Lake CPU raster. The
Iron Lake WC aperture mapping is now disabled conservatively for all Gen5
devices because Haiku cannot determine whether the graphics device is mapped
by VT-d; Linux disables WC for the affected Iron Lake D/M + IOMMU case. The
Gen5 CPU raster path remains excluded until the global SNBT PTE format,
IOMMU-safe teardown ordering, and CPU primary-plane state validation are
completed.

This is source-level implementation only. The new allocation/programming
path has not yet been compiled or exercised on physical 965/G45 or Iron Lake
hardware. The GART's ability to reserve the page is provided by the locked
kernel area allocation; no independent firmware resource reservation API is
being claimed.


Iron Lake CPU primary-plane PRM review (2026-12-17)
----------------------------------------------------

The Iron Lake CPU Display Registers volume is now available and resolves the
previous primary-plane register-bank uncertainty. Volume 3 Part 2 is explicitly
the CPU Display Registers manual for DevILK. It defines the Primary A plane
registers at DSPACNTR 0x70180, DSPALINOFF 0x70184, DSPASTRIDE 0x70188,
and DSPASURF 0x7019C; Primary B has its corresponding register set. It
states that DSPASURF is a graphics-aperture offset translated through the
global GTT, that DSPALINOFF provides linear byte panning, and that a linear
plane ignores DSPATILEOFF. The linear stride must be 64-byte aligned and is
limited to 32 KB. The surface base is 4 KB aligned. The primary A plane is
connected to pipe A. These are the correct CPU-side registers for a Gen5
live-plane validator; the PCH display volume is not the plane-register
source.

The same PRM specifies that DSPACNTR bit 14 (Trickle_Feed_Enable) must always
be programmed to 1 on Iron Lake. Pipe::Enable() now explicitly sets bit 14
for INTEL_GROUP_ILK while enabling the plane, rather than relying on the BIOS
value being preserved. This is a concrete Gen5 display-programming correction.

The Gen5 plane layout is sufficiently close to the legacy 965/G4x layout to
reuse the same base/stride/linear-offset validation primitives once the CPU
raster gate is reconsidered. The current CPU raster allowlist still excludes
Iron Lake, and WC is now disabled for all Iron Lake devices because Haiku
cannot determine whether VT-d maps the graphics device. Do not add Iron Lake
to the allowlist until global SNBT (not PPGTT) PTE cache policy and the
VT-d-safe GTT teardown/idle ordering are resolved.

Additional Iron Lake CPU Display Registers reference:

* Intel Iron Lake PRM Volume 3 Part 2, CPU Display Registers, Doc Ref
  IHD_OS_V3Pt2_3_10: primary A control/format and required bit 14, pp. 176-179;
  linear offset, stride, surface base, and live surface base, pp. 180-183;
  primary B plane, pp. 184 onward:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol3_part2r2.pdf

Flush-page teardown safety note
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

When tearing down a driver-owned IFPADDR page, the GART first checks that the
register still names the page allocated by this driver. It restores the saved
register values and verifies the restoration before freeing the page. If the
register restore cannot be verified, the page is intentionally retained
rather than freed while the chipset may still reference it. This is a
fail-safe leak on an exceptional hardware/configuration failure, preferable
to leaving IFPADDR pointing at memory returned to the allocator.


IFPADDR setup rollback hardening (2026-12-17)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A final source review found an exceptional failure-path lifetime hazard in the
new Gen4/Gen5 flush-page provisioning code. If the chipset accepted a
partially programmed IFPADDR value but then refused the attempt to restore the
original high/low register values, the AreaKeeper would previously release
the allocated page on function exit. That could leave the chipset referencing
a physical page returned to the general allocator.

The setup rollback now reads back both original register dwords. If either
value cannot be restored and verified, the newly allocated area is detached
from automatic cleanup and intentionally retained. This is a deliberate
fail-safe leak: retaining one page is preferable to allowing the chipset to
DMA/flush against memory that may have been reassigned. The normal successful
path and verified rollback path retain their existing cleanup behavior.

This change hardens only the exceptional IFPADDR programming failure path. It
does not alter the Gen4 enablement gates and does not enable Gen5 CPU raster.
The Gen5 global SNBT PTE field semantics and Iron Lake-M VT-d idle-before-
unmap requirement remain unresolved. The Iron Lake PRM Volume 1 Part 1
describes the SNBT/PPSNBT table model but explicitly directs the reader to
the SNBT Range chapter for the PTE bit definition; the PPGTT PTE definition
must not be substituted for that global-table definition.

References:
* Intel Iron Lake PRM Volume 1 Part 1, section 6.7, Graphics Translation
  Tables (global SNBT and PPSNBT; directs to SNBT Range for PTE bits):
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part1r2.pdf
* Linux i915 historical GGTT implementation, which distinguishes the
  legacy GMCH path (Gen5 and earlier) from Gen6+ GGTT PTE encoders:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/77a1c68a96f4e018860033f3827602014a4f1663/drivers/gpu/drm/i915/i915_gem_gtt.c


Gen4/Gen5 source isolation follow-up (2026-12-17)
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The GART PTE encoder now has an explicit Iron Lake branch rather than
allowing Gen5 to fall through the Gen4 condition. This is intentionally a
source-structure clarification, not a new hardware claim or a change to the
encoded PTE value: Iron Lake continues to use the existing 36-bit
physical-address extension, but its global SNBT mapping/cache policy is
unqualified and must not inherit the 965 PRM's Gen4 mapping-type justification.

The accelerant allowlist was rechecked: only 965/G4x (Gen4) is admitted from
the Gen4/Gen5 legacy group. Iron Lake remains excluded. The GART mapping also
keeps write-combining disabled for every Iron Lake device, not merely the
Iron Lake-M + VT-d case, because Haiku does not currently determine the
graphics device's IOMMU mapping state. This is conservative and prevents the
CPU raster path from treating an unknown VT-d configuration as safe.

The official Iron Lake Volume 1 Part 1 PRM states that global SNBT and PPSNBT
are arrays of 32-bit PTEs, that the tables reside in unsnooped system memory,
and that the global SNBT must be programmed through SNBTADR. Crucially, it
explicitly refers the reader to the SNBT Range chapter for the PTE bit
definition. The available Volume 1 text therefore does not establish the
global PTE mapping-type/cache policy required to enable CPU writes through
the aperture. It also distinguishes Main Memory from snooped System Memory
addresses and warns that batch buffers must not be mapped to snooped PCI
addresses; neither statement is a substitute for the missing global PTE
definition.

The Iron Lake CPU display PRM documents the primary-plane
Trickle_Feed_Enable requirement; Haiku now sets it for Iron Lake plane
programming. This resolves that specific plane-programming omission, but
does not replace a live readback validator for the Iron Lake CPU/PCH display
paths.

No Gen5 CPU raster enablement is made. The outstanding gates remain:
(1) obtain the SNBT Range PTE definition and prove the aperture's required
mapping type, (2) validate active Iron Lake CPU/PCH primary-plane state and
complete fetch bounds, and (3) implement or prove safe VT-d-aware GPU idle
and GTT teardown ordering.

References:
* Intel Iron Lake PRM Volume 1 Part 1, section 6.7 (global SNBT description
  and explicit pointer to SNBT Range for PTE bit definitions):
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part1r2.pdf
* Intel Iron Lake PRM Volume 1 Part 1, section 5.1.3 (display engine pipeline
  and display/cursor register address ranges):
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part1r2.pdf


GART teardown lifetime audit (2026-12-17)
-----------------------------------------

A source-level teardown audit found an additional unresolved lifetime issue
that is independent of the Iron Lake SNBT PTE definition.

* `intel_extreme_uninit()` disables/removes interrupt handling and then calls
  `gGART->unmap_aperture()`. The reviewed path does not perform an explicit
  GPU-idle handshake or disable the active primary display planes before
  unmapping the GART.
* `intel_unmap()` restores an IFPADDR value owned by this driver before
  releasing its backing page, and it deliberately retains that page if
  restoration cannot be verified. That is a useful local lifetime safeguard.
  However, the function does not establish that the GPU/display engines have
  stopped issuing GTT translations before the scratch-page area and aperture
  mappings are released.
* The GTT page-table enable register is programmed during aperture creation.
  The teardown path currently does not visibly disable that translation
  mechanism and verify the disable before releasing the GTT-related backing
  resources.
* A GTT teardown fix cannot simply disable the page table unconditionally:
  an active display plane may still fetch its scanout surface through the
  GTT. The required ordering must first be defined by the device lifecycle:
  stop new accelerant users, disable primary planes and relevant display
  fetches, idle command streamers/engines as applicable, then disable the
  GTT translation path and verify register state before releasing backing
  pages. The exact supported sequence must be checked against each chipset's
  PRM and Haiku's driver lifecycle contract.

This is a source audit finding, not proof that the current unload path
releases memory while hardware is actively accessing it on every supported
system. It does mean that the implementation has no demonstrated hardware
quiescence guarantee at this boundary. Do not claim Gen4/Gen5 teardown is
qualified, and do not add a speculative PGETBL disable write that could
interrupt active scanout. The next implementation step is to trace the full
accelerant/device shutdown contract and add a chipset-qualified quiesce
sequence with readback and failure-safe resource retention.

The Gen5 mobile VT-d workaround remains a separate requirement: a GPU-idle
operation for ordinary teardown must not be assumed to implement the
Iron Lake-M + IOMMU-specific ordering unless its conditions and required
scope are verified.


Accelerant-to-device shutdown trace (2026-12-17)
------------------------------------------------

The lifecycle trace narrows the missing quiesce contract:

* `intel_uninit_accelerant()` in
  `src/add-ons/accelerants/intel_extreme/accelerant.cpp` deletes the mode
  list, destroys the primary accelerant locks, and uninitializes the primary
  ring buffer. It does not explicitly disable primary display planes or
  request a hardware-idle acknowledgement before tearing down the ring.
* `device_close()` in
  `src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp` is currently
  a no-op. The final `device_free()` decrements `open_count`; when the final
  reference is released it calls `intel_extreme_uninit()`.
* `intel_extreme_uninit()` removes interrupt handling and calls the GART
  unmap routine. No explicit plane-disable or GPU-idle sequence appears
  between the final device reference and GART unmapping in the reviewed
  functions.

This confirms that the GART teardown concern is not resolved by an explicit
shutdown sequence in these functions. It does not establish whether a
higher-level app_server or accelerant lifecycle invariant guarantees that
scanout and GPU access have already stopped. That external contract must be
verified before choosing where to add a quiesce handshake. The implementation
must also handle cloned accelerants and outstanding device references without
allowing the final device-free path to race active display users.

Do not destroy the ring buffer or release GTT-backed resources on the
assumption that clearing the accelerant locks idles the hardware. A lock
prevents concurrent software operations; it is not a hardware completion
fence.


Iron Lake PRM follow-up and legacy PTE encoder tests (2026-12-17)
-----------------------------------------------------------------

The actual Intel OpenSource HD Graphics PRM, Volume 1 Part 1,
IHD_OS_V1Pt1_3_10 (March 2010), was re-opened and checked at section 6.7,
printed page 107 (PDF page 106). It establishes the following for Iron Lake:

* SNBT and PPSNBT are memory-resident arrays of 32-bit PTEs.
* The translation tables reside in unsnooped system memory.
* The global SNBT is programmed through the SNBTADR range; PPSNBT is
  programmed directly in memory.
* The section explicitly defers the PTE bit definition to a separate
  "SNBT Range" chapter.

The available Volume 1 Part 1 PDF ends without supplying that referenced
chapter. Searches of the available public PRM mirrors did not locate the
actual SNBT Range chapter or a primary Intel document defining the global
SNBT PTE cache/mapping policy. Do not substitute a PPGTT PTE definition,
the 965 PRM's mapping type, or memory-object cache-control fields for the
missing global SNBT entry definition.

A small shared helper now isolates the 36-bit physical-address extension
encoding used by the i965-style 32-bit GTT PTE path:
`headers/private/graphics/intel_extreme/intel_legacy_gtt_pte.h`.
The Gen3 G33/Pineview, Gen4, and Iron Lake address-extension branches use
this checked helper. It validates page alignment and the 36-bit address
limit, and it encodes physical address bits 35:32 into PTE bits 7:4. It
intentionally does not set any cacheability or snoop policy bits; those
remain chipset-specific and are not newly asserted for Iron Lake.

A standalone test target,
`IntelLegacyGttPteTest`, covers zero and ordinary 32-bit addresses,
36-bit extension encoding, the maximum page-aligned 36-bit address,
unaligned addresses, out-of-range addresses, and a null output pointer.
The test target is registered in the Intel Extreme test Jamfile. A local
g++ C++17 `-Wall -Wextra -Werror` smoke harness for the helper logic passed
after correcting the maximum-address test vector. This is not a Haiku Jam
build, a full kernel build, or a hardware test.

The Iron Lake CPU-raster exclusion remains in place. This refactor makes
address encoding explicit and testable; it does not resolve the missing
SNBT cache-policy authority, primary-plane validator, or VT-d-aware teardown.


Intel-hosted Iron Lake PRM inventory (2026-12-17)
-------------------------------------------------

Intel's official Graphics for Linux PRM index lists the complete Iron Lake
manual set, including Volume 1 Part 3, "Graphics Core - Memory Interface and
Commands Render Engine", as a separate 1.21 MB attachment, plus Volume 3
Part 2 (CPU display registers) and Volume 3 Part 3 (PCH display registers).
The public Volume 1 Part 1 PDF alone is therefore not the full memory-interface
manual set. The next authoritative lookup is Volume 1 Part 3 for the referenced
SNBT Range definition, and Volumes 3 Parts 2 and 3 for CPU/PCH plane state.
Official index:
https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2010.html

This corrects the scope of the earlier search: the referenced SNBT Range
definition may be in Volume 1 Part 3, not in Volume 1 Part 1. Do not mark the
definition unavailable until Volume 1 Part 3 has been inspected.


Iron Lake CPU/PCH display PRM audit and scanout validation (2026-12-17)
------------------------------------------------------------------------

The complete display-side PRMs were located and inspected:

* Volume 3 Part 2, IHD_OS_V3Pt2_3_10, is explicitly the CPU Display Registers
  manual for [DevILK].
* Volume 3 Part 3, IHD_OS_V3Pt3_3_10, is the PCH Display Registers manual
  for [DevIBX]. Its display diagram states that display plane and pipe
  functions are in the CPU; most port functions are in the PCH. FDI carries
  pixel data from the CPU display engine to the PCH display engine. Thus the
  framebuffer-fetch primary planes are CPU-side, not a separate PCH primary
  plane model.
* The CPU PRM's DSPACNTR (0x70180) bit 31 is Primary_Plane_Enable. Clearing
  it stops that plane's memory fetches and makes its output transparent.
* DSPACNTR bit 14 is Trickle_Feed_Enable. The [DevILK] note explicitly
  requires this bit to be programmed to one. The source's existing Pipe
  programming already sets it.
* DSPACNTR bit 10 selects X-tiled versus linear surface interpretation.
  DSPALINOFF is at 0x70184, DSPASTRIDE at 0x70188, and DSPASURF at 0x7019c.
  Linear stride is byte-based, 64-byte aligned, and limited to 32KB.
  DSPASURF is a graphics-aperture address mapped through the global GTT.
* The PRM's full display disable sequence first disables panel backlight and
  panel power, disables CPU planes, disables the CPU panel fitter and CPU
  pipe, then waits for CPU pipe-off status. This is a documented quiesce
  sequence for a deliberate display shutdown; it must not be applied blindly
  during a live display handoff.

The accelerant now performs a dedicated Iron Lake primary-plane validation
using the CPU plane register layout. In addition to the existing active-plane,
linear-tiling, format, base, stride, panning, and fetched-surface bounds
checks, every active Iron Lake primary plane must have DSPxCNTR bit 14 set.
The check is covered by new positive, inactive-plane, and missing-trickle-feed
test cases in IntelLegacyScanoutTest. The validator is called for Iron Lake
during engine capability probing, but the CPU raster path remains fail-closed:
the GART aperture is still not marked write-combining for Iron Lake, and the
global SNBT cache policy and VT-d ordering are still unqualified.

The memory-interface PRM follow-up also narrows the PTE search:

* Volume 1 Part 2, IHD_OS_V1Pt2_3_10, section 1.2.1 documents the GTTADR
  alias, but does not give the global Iron Lake SNBT PTE bit layout.
* Its section 1.3.2 PPGTT PTE table describes the DevCTG per-process table,
  not the Iron Lake global SNBT PTE. Its 39-bit address-extension and
  cacheability fields must not be copied into the Iron Lake global PTE path.
* Volume 1 Part 3, IHD_OS_V1Pt3_3_10, covers render-engine registers and
  commands, but contains no SNBT Range section or PTE layout.
* Volume 1 Part 1 still explicitly points to the missing SNBT Range chapter
  for global PTE bit definitions.

Thus the actual Iron Lake global SNBT PTE policy remains unproven despite
locating and inspecting all three available Volume 1 parts.

GART scratch-page lifetime correction
-------------------------------------

The GART teardown audit found a concrete resource-lifetime defect in
`intel_unmap()`: aperture teardown removed the kernel mapping of the GTT
and freed the scratch-page area, but did not disable the global GTT. The
hardware GTT therefore remained enabled with unused entries still containing
valid PTEs to the scratch page. Releasing that page could leave those entries
translating to physical memory later returned to the allocator.

The GART now retains its locked scratch-page area for the lifetime of the
GART module and reuses the same physical page if the aperture is initialized
again. It no longer frees the scratch page while the global GTT remains
enabled. This intentionally retains one page rather than risk a stale GTT
translation targeting reallocated RAM. A future chipset-qualified shutdown
may release it only after proving the global GTT is disabled or every
reference to that page has been invalidated and flushed.


Iron Lake CPU-aperture coherency constraint (2026-12-17)
-------------------------------------------------------

A further safety-critical statement was confirmed in Iron Lake Volume 1
Part 2, section 3.3.1 (Graphics Address Path, printed page 28): CPU accesses
to graphics memory are not snooped on the front-side bus after GTT
translation. The PRM explicitly warns that pages mapped cacheable in the GTT
will not be coherent with CPU cache state when accessed through the graphics
memory aperture.

This confirms why the missing global SNBT PTE cache/mapping policy is a hard
gate, not a documentation nicety. The Gen5 aperture must remain non-WC and
the CPU raster path must remain disabled until the actual global SNBT PTE
encoding is established. The PPGTT cacheability fields in section 1.3.2
cannot be substituted: that section's table is for the DevCTG per-process
table, not the Iron Lake global SNBT. The relevant official manual is
IHD_OS_V1Pt2_3_10:
https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part2r2.pdf

The Iron Lake scanout validator additionally now enforces the CPU PRM's
primary-plane surface alignment (4KB), linear stride alignment (64 bytes),
and maximum stride (32KB). These are display-plane format constraints only;
they do not relax the GTT cacheability gate.


Command-ring shutdown and Iron Lake ring-memory qualification (2026-12-17)
----------------------------------------------------------------------------

The Iron Lake Volume 1 Part 3 PRM further establishes:

* RING_BUFFER_START (0x2038) contains the ring's GraphicsAddress and states
  that all ring-buffer pages must map to Main Memory (uncached); ring-buffer
  addresses are always translated through the global GTT.
* RING_BUFFER_CONTROL (0x203c) bit 0 enables/disables the ring. The PRM says
  the ring can be disabled regardless of whether valid instructions are
  pending. A disabled ring with HEAD equal to TAIL invalidates state currently
  loaded in hardware.
* The PRM's INSTPM Sync Flush note separately requires the command parser to
  be stopped and Rings Idle observed before requesting a Sync Flush. The
  current accelerant does not use this sequence during ring teardown.

The accelerant teardown order was corrected so the primary command ring is
disabled before the accelerant and engine locks are destroyed. The disable
write is followed by a RING_BUFFER_CONTROL readback to flush the posted MMIO
write and detect a ring that did not report disabled. The kernel currently
retains the ring allocation rather than freeing it during unmap, so a failed
disable readback does not immediately return the ring's backing memory to the
allocator.

The primary accelerant's initialization rollback was also audited. Lock
creation failures now unwind only locks that were successfully initialized.
If mode-list creation fails after ring setup, the failure path disables the
ring and destroys both shared locks before dropping the primary accelerant's
device/shared-info references. This closes a separate error-path leak where
a failed accelerant initialization could leave an enabled command ring and
initialized locks behind.

This does not yet implement a complete command-streamer idle protocol. In
particular, the PRM's Rings Idle mechanism is referenced by the Sync Flush
programming note, but its complete stop/idle sequencing has not been wired
into the current driver teardown. A future ring-memory reclamation change
must not free the ring allocation until a chipset-qualified idle/disable
sequence has been confirmed.

This is also relevant to Gen5 qualification: the Iron Lake PRM requires ring
buffer pages to be Main Memory (uncached), and ring addresses use the global
GTT. Because the global SNBT PTE cache/mapping fields remain unverified, the
ring path is not newly declared qualified for Iron Lake. CPU-only 2D rendering
remains independent of the ring and remains disabled on Gen5 until the
aperture coherency and VT-d requirements are resolved.


Render command-streamer idle register authority check
------------------------------------------------------

The Iron Lake Volume 1 Part 3 render-engine manual references MI_MODE's Stop
Rings and Rings Idle fields from the INSTPM Sync Flush programming note, but
the available Part 3 text does not provide the render MI_MODE register address
and bit definition. Volume 1 Part 4 documents VCS_MI_MODE at 0x1209c for the
video codec command streamer; Volume 1 Part 5 documents BCS_MI_MODE at
0x2209c for the blitter command streamer. Those are separate engines and
their register offsets must not be copied into the primary render ring path
at 0x2030.

Accordingly, the current code only disables the primary ring through its
documented RING_BUFFER_CONTROL bit 0 and verifies the posted write by readback.
It does not claim a verified Render-CS Stop-Rings/Rings-Idle handshake. The
ring backing allocation remains retained by the kernel; do not add ring-memory
reclamation or a guessed MI_MODE access until the Render-CS MI_MODE register
definition and required sequencing are established from the applicable
primary Intel PRM or errata.

Current Gen5 enablement update (2026-12-17)
-------------------------------------------

The latest source change adds an explicit aperture memory-type capability:
`B_APERTURE_INFO_UNCACHED`. The Intel GART maps the Iron Lake aperture with
`B_UNCACHED_MEMORY`, publishes that fact, and does not mark it WC. The
accelerant accepts this attribute only for the desktop Iron Lake model
(`INTEL_MODEL_ILKG`); mobile Iron Lake (`INTEL_MODEL_ILKGM`) remains rejected.
This is a deliberate split because Linux's Iron Lake GTT code identifies a
Gen5 mobile VT-d idle-before-unmap workaround. Haiku does not yet have the
equivalent IOMMU-state query or GPU-idle sequence.

The mode-setting path now allocates Iron Lake framebuffers with
`B_APERTURE_NON_RESERVED` so the CPU raster target is ordinary system memory
rather than BIOS-reserved stolen memory. The 128KB alignment requirement
remains limited to 965/G45; Iron Lake's own validator enforces its 4KB
surface alignment and 64-byte stride requirements.

The Iron Lake global PTE definition remains an Intel-documentation gap: the
public Volume 1 Part 1 points to the separate SNBT Range chapter for the PTE
bit layout. Upstream Linux i915 corroborates the valid-bit + i965 36-bit
address-extension writer and its default non-cache-requesting policy, but
that is not a substitute for the missing Intel chapter. The CPU mapping is
therefore explicitly uncached, and the implementation does not copy Gen4's
mapping-type bits into Iron Lake entries.

This is a guarded source-level enablement for Iron Lake desktop, not a
completed Gen5 qualification. Full Haiku build, test target execution, and
physical Iron Lake desktop testing remain outstanding. Iron Lake mobile,
ring reclamation, and VT-d-aware GTT unbind ordering remain unresolved.

Gen4 (965/G35/G45) PTE authority and explicit encoding (2026-12-17)
-------------------------------------------------------------------

The Intel 965/G35 Graphics PRM, Volume 1, section 8.2.1, "Global Virtual
Memory", page 208, defines the global-GTT PTE mapping type:

* Mapping type 00 targets Main Memory and is not snooped.
* Mapping types 01 and 10 are reserved.
* Mapping type 11 targets cacheable System Memory and causes processor-bus
  snooping; the PRM says this mapping must not be targeted by the processor
  through the graphics-memory range.
* PTE bits 7:4 carry physical address bits 35:32, bit 0 is Valid, and bits
  11:8 plus bit 3 are reserved.

The same PRM's DSPASURF definition requires a 128KB-aligned base for linear
memory. Its GMADR range is prefetchable so the processor can apply USWC/write
combining. These requirements support the existing Gen4 CPU-raster policy:
ordinary non-reserved Main Memory pages, PTE mapping type 00, a WC CPU
aperture, a chipset flush page, a 128KB-aligned linear surface base, and
validated DSPx primary-plane state.

The Gen4 GTT PTE writer now calls a dedicated pure helper that encodes the
36-bit address extension, sets Valid, and deliberately leaves mapping-type
bits 2:1 clear. The new test checks mapping type 00, the valid bit, 36-bit
address extension, alignment rejection, and out-of-range rejection. This
makes the Gen4 PTE policy explicit and prevents a later refactor from
accidentally setting the cacheable mapping type used for CPU-incoherent
graphics-aperture access.

This is a source-level correctness improvement, not proof of full Gen4
hardware enablement. The standalone C++17 helper smoke test passed with
-Wall -Wextra -Werror. The actual Haiku Jam test target, complete build, and
physical 965/G45 hardware tests remain outstanding.

Primary reference:
* Intel 965 Express Chipset Family and Intel G35 Express Chipset Graphics
  Controller PRM, Volume 1, January 2008, section 8.2.1, "GTT Page Table
  Entries (PTEs)", page 208; section 2.10.5.8, "DSPASURF", page 164.
  https://kiwitree.net/~lina/intel-gfx-docs/prm/g35/965_g35_vol_1_graphics_core_0.pdf

Gen4 primary-plane stride validation (2026-12-17)
--------------------------------------------------

The official Intel G45 Volume 3 Display Registers PRM, section 2.10.5.3,
states that DSPASTRIDE is measured in bytes and that a linear display stride
must be 64-byte aligned. The same section describes the double-buffered
update relationship: when changing stride and surface together, stride is
programmed before the surface/start register, whose write arms the update.
Section 2.10.5.8 confirms that DSPASURF is written last and requires a
128KB-aligned base for linear memory.

Haiku's mode calculation already rounds bytes-per-row up to a 64-byte
boundary, and its framebuffer programming writes the linear offset before
DSPASURF. The live scanout validator, however, previously compared the
stride register against the expected pitch without independently validating
the architectural alignment requirement. It now rejects zero or non-64-byte
linear strides before admitting the CPU raster path. The pure helper has
positive, unaligned, and zero-pitch tests in IntelLegacyScanoutTest.

This is a validation hardening change; it does not change the modeset
register sequence or claim physical Gen4 qualification. The 965/G35/G45
PRM's 128KB linear surface-base requirement remains enforced separately.

Primary reference:
* Intel 965G Express Chipset Family and Intel G35 Express Chipset Graphics
  Controller PRM, G45 Volume 3: Display Registers, January 2009,
  document 321394-001, sections 2.10.5.2, 2.10.5.3, and 2.10.5.8.
  https://cdrdv2-public.intel.com/691013/g45_vol_3_register_0_0.pdf

Gen4 modeset ordering and disconnected-pipe quiescence (2026-12-17)
------------------------------------------------------------------

A review against the official G45 Volume 3 Display Registers PRM, section
2.2.2, found two related Gen4 lifecycle hazards.

First, the non-Tiger-Lake modeset path called
set_display_power_mode(sharedInfo.dpms_mode) before writing the new
DSPxSTRIDE values. For DPMS-on, that function enables the pipes and planes
and calls set_frame_buffer_base(), so the newly allocated framebuffer could
be exposed briefly with the previous mode's pitch. The Gen4 path now writes
both primary-plane stride registers, publishes the new mode/pitch, and
programs the linear offset plus surface base while the pipes are still off.
It then restores the saved DPMS state. DSPxSURF remains the final register
write in the framebuffer programming helper, matching the PRM's arm/update
rule.

Second, the previous DPMS-off helper disabled pipes by iterating connected
ports. A disconnected or EDID-less port can still have a firmware-enabled
pipe, so port connectivity is not a sufficient quiescence test before
releasing the old framebuffer. For Gen4 965/G45, DPMS-off now walks every
known pipe and calls Pipe::QuiesceGen4(). That operation disables the primary
plane, waits for vblank, clears the pipe enable bit, and polls the hardware
PIPE_STATE status until the pipe is confirmed off or a bounded timeout is
reported.

These changes are limited to the Gen4 965/G45 path. They do not change the
other generations' port-driven DPMS behavior. The sequence follows the G45
PRM requirements that planes be disabled before a pipe is disabled or its
timings changed, that pipe-off status be observed before disabling dependent
resources, and that the DPLL remain enabled until ports are disabled and
the pipe is completely off.

This is a source-level lifecycle correction. No complete Haiku build,
actual Jam test-target run, or physical Gen4 modeset test has yet been
performed. The subsequent bounded pipe-off and pipe-on checks are documented
below; neither source-level review nor status-bit polling substitutes for
physical Gen4 modeset and teardown qualification.

Primary reference:
* Intel 965G Express Chipset Family and Intel G35 Express Chipset Graphics
  Controller PRM, G45 Volume 3: Display Registers, January 2009,
  document 321394-001, sections 2.2.1, 2.2.2, and 2.10.5.2–2.10.5.8.
  https://cdrdv2-public.intel.com/691013/g45_vol_3_register_0_0.pdf


Gen4 bounded pipe-off confirmation (2026-12-18)
------------------------------------------------

The follow-up audit found that the earlier Gen4 DPMS-off change still did
not confirm the pipe's hardware state. Clearing PIPECONF bit 31 and reading
back an unrelated display register only posts the MMIO write; it does not
prove that the pipe has completed its shutdown transition.

The Gen4 path now has a dedicated `Pipe::QuiesceGen4()` operation. It
disables the primary plane first, posts that write, waits for vblank, clears
PIPECONF enable, posts the pipe write, and polls PIPECONF's PIPE_STATE bit
30 for up to 50 ms. A timeout is returned as `B_TIMED_OUT`.

Gen4 DPMS-off walks every known pipe and propagates a quiescence failure.
The DPMS API updates its saved mode only after the transition succeeds.
Modesetting checks DPMS-off before freeing the previous framebuffer; on a
pipe-off timeout it returns without freeing or replacing that allocation.
If restoring DPMS after installing the new mode fails, the new framebuffer
is retained because the hardware may have partially resumed and could be
fetching from it.

The check is deliberately limited to Gen4 965/G35/G45. Other generations
retain their existing enable/disable path. The 50 ms timeout is a bounded
software safety limit, not an Intel-specified transition duration; actual
hardware testing must confirm it is sufficient across supported Gen4
devices and modes.

This is still source-level hardening, not hardware qualification. The
complete Haiku build, actual accelerant/Jam tests, and physical Gen4 testing
remain outstanding.


Gen4 GTT flush-register applicability check (2026-12-18)
-------------------------------------------------------

The 965/G35 Volume 1 PRM, section 8.2.1.1, gives a four-step sequence for
changing the GGTT directly in memory or changing its base: flush the graphics
pipeline, write GFX_FLSH_CNTL, update the GGTT/base, then write
GFX_FLSH_CNTL again. Section 8.6.9 defines GFX_FLSH_CNTL at MMIO 0x2170 as
write-only; a CPU dword/qword write flushes the GWB. Reading this register is
undefined.

This register is not automatically required for the current Haiku Gen4
writer. The GART maps the documented GTTADR alias within GTTMMADR and writes
PTEs through that alias. The same PRM explicitly says that writes through
GTTADR are snooped by the device and invalidate internal TLBs as required.
The GFX_FLSH_CNTL sequence is for direct-memory GTT updates made without
using GTTADR. The Gen4 code must continue to use the alias path; a future
change to direct physical GGTT writes would need to implement the complete
PRM flush sequence rather than assuming the IFPADDR flush page is equivalent.

The current post-PTE sequence (GTT readback, ordered CPU stores, then the
chipset IFPADDR flush-page write) is the separate chipset-flush mechanism
corroborated by the Linux i9xx/i965 GTT implementation. This review does not
justify adding an unnecessary GFX_FLSH_CNTL write to the GTTADR path.

Primary reference:
* Intel 965/G35 Graphics PRM, Volume 1, sections 8.2.1.1 and 8.6.9,
  printed pages 203–205 and 234:
  https://cdrdv2-public.intel.com/690868/965-g35-vol-1-graphics-core-0.pdf
* Intel G45 Volume 1a Graphics Core PRM, section 8.2.1 and register map:
  https://cdrdv2-public.intel.com/691004/g45_vol_1a_core_updated.pdf


Gen4 pipe-on confirmation (2026-12-18)
--------------------------------------

The pipe lifecycle audit also found that Gen4 DPMS-on previously called the
void `Pipe::Enable(true)` path and reported success without checking the
hardware's PIPE_STATE status. A failed pipe transition could therefore be
reported as a successful DPMS restore even though the primary plane might
not be scanning out.

Gen4 now uses `Pipe::EnableGen4()` from `Port::Power()`. It sets the pipe
enable bit, polls PIPE_STATE for up to 50 ms, and only then waits for vblank
and enables the plane. Timeout returns `B_TIMED_OUT`; the plane remains
disabled. The DPMS pipe loop now propagates Port::Power() errors. The
existing non-Gen4 Pipe::Enable() behavior is unchanged.

Together with `QuiesceGen4()`, this makes Gen4 DPMS transitions checked in
both directions: pipe-off must be observed before a modeset can release the
old framebuffer, and pipe-on must be observed before the plane is exposed.
The 50 ms limit is a driver safety bound, not a timing guarantee from Intel;
validate it on physical 965/G35/G45 devices.


Gen4 legacy LVDS DPMS wait bound (2026-12-18)
--------------------------------------------

A DPMS audit found that the pre-PCH LVDS panel power path waited for
PP_STATUS.PANEL_POWER_ON with an unbounded polling loop. If the panel
sequencer or status register failed to transition, a DPMS request could
hang indefinitely.

The legacy LVDS path now uses a bounded 500 ms status wait and returns
B_TIMED_OUT if the requested panel power state is not observed. The
accelerant propagates that error instead of reporting DPMS success. PCH
panel sequencing remains delegated to the PCH power sequencer and retains
its existing behavior.

The 500 ms value is a driver safety limit, not a replacement for the
firmware-programmed panel power sequencing delays or an Intel timing
guarantee. The G45 Volume 3 PRM describes PP_STATUS as a read-only
indication of panel power sequencing state and explains that panel power
sequencing may remain active during power-up or power-down. Physical
LVDS-panel testing is required to validate the timeout across supported
mobile 965/G45 systems.

Primary reference:
* Intel G45 Volume 3: Display Registers, section 2.9.1.1, PP_STATUS:
  https://cdrdv2-public.intel.com/691013/g45_vol_3_register_0_0.pdf


Gen2 SMP cache-drain primitive audit (2026-12-18)
-------------------------------------------------

The Haiku kernel source audit found that a system-wide CPU callback mechanism
already exists; a new architecture-specific rendezvous implementation is
not inherently required just to execute a cache operation on every CPU.

The private kernel SMP interface declares
`smp_broadcast_ici(SMP_MSG_CALL_FUNCTION, ..., SMP_MSG_FLAG_SYNC)`. Its
callback type is `smp_call_func`, and the synchronous flag waits until all
participating CPUs have processed the callback. The kernel's
`src/system/kernel/arch/x86/arch_cpu.cpp` also uses an explicit multi-CPU
rendezvous around cache disable/invalidate/enable operations for MTRR
updates. This demonstrates an established kernel pattern for coordinated
cache maintenance.

There are important constraints before using this from the Intel GART
module:

* The callback runs through the inter-CPU interrupt/message path. The GART
  flush call must be made from a context that can safely wait for a
  synchronous ICI; it must not be invoked from an interrupt handler or while
  holding a lock needed by another CPU to process its ICI.
* `smp_broadcast_ici()` has an early-boot fallback when ICI is not enabled;
  that fallback invokes the callback locally. A driver must not assume that
  a broadcast necessarily reaches every CPU during early initialization.
* The interface is declared in the private kernel SMP header and is not a
  general-purpose public driver ABI. Its availability and intended use from
  this add-on must be checked against the module build/link environment before
  adopting it.
* A successful all-CPU `wbinvd` still does not perform the undocumented
  Gen2 GMCH HIC operation. It addresses only the processor-cache portion of
  the legacy Linux sequence.

The current GART callback `intel_flush_tlbs()` returns void, and its fallback
performs `wbinvd` only on the calling CPU. The existing GART manager also
cannot retain framebuffer backing pages based on a reported flush failure
because the callback contract does not return a status. Do not change this
contract piecemeal: first audit every GART module implementation and caller,
then migrate the interface consistently if an error-reporting flush is
needed.

**Updated blocker status:** Haiku has a plausible existing synchronous SMP
broadcast primitive, so the earlier statement that an SMP rendezvous
primitive itself must be invented is too broad. The remaining blockers are
validation of the driver's legal calling context and linkage, an Intel-backed
GMCH flush operation for each supported Gen2 chipset, and an error-propagating
GART lifetime contract. Gen2 CPU raster remains disabled.


GART manager failure-path hardening (2026-12-18)
------------------------------------------------

The shared AGP/GART manager was audited because its allocation lifetime is
common to the Intel generations. Two unsafe failure paths were found and
hardened in `src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp`.

* `Aperture::DeleteMemory()` previously ignored `UnbindMemory()` errors and
  freed the allocation anyway. It now returns a status and retains the
  allocation, page backing, and aperture bookkeeping when unbind fails.
  `free_memory()` and `unbind_aperture()` propagate that failure rather
  than reporting successful release.
* `Aperture::BindMemory()` previously returned immediately if a later page
  bind failed, leaving earlier PTE writes installed. It now attempts to
  unbind every page installed earlier in that batch and flushes the GART
  after rollback. The same rollback is attempted if a later
  `get_memory_map()` operation fails. If rollback itself fails, the memory
  object is marked bound so cleanup retries unbind and will not free
  manager-owned backing pages while a translation may remain.
* The aperture destructor now stops teardown if an outstanding mapping cannot
  be removed. It intentionally retains the module reference and backing
  allocations instead of deleting the GART provider while hardware may still
  reference those pages.

This is defensive lifetime hardening, not a complete GART recovery protocol.
The GART module callback `flush_tlbs()` still returns void, so the manager
cannot distinguish a successful hardware flush from a timeout or failed
flush. The externally supplied-area bind path also does not yet establish an
explicit page pin/reference that the manager can retain if rollback fails;
callers must continue to honor the bind/unbind lifetime contract. A future
interface revision should add a status-returning flush operation and a
well-defined page/area ownership contract, with all GART providers and callers
updated together.

Gen2 CPU raster remains disabled. These manager changes reduce the chance of
releasing pages after a known PTE/unbind error; they do not supply the missing
Intel Gen2 GMCH flush semantics or qualify scanout coherency.

## GART provider contract and aperture teardown audit (2026-12-18)

The in-tree GART bus-module provider audit found one production provider:
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`. The GART test module
also implements the callback table in
`src/tests/add-ons/kernel/bus_managers/agp_gart/gart_tester.cpp`.
The Radeon PCI GART implementation is a separate private allocator and does
not implement this bus-module interface. The legacy NVIDIA, skeleton, and VIA
accelerant AGP files use the AGP manager interface, not the GART bus-module
flush callback.

The shared `agp_gart_bus_module_info::flush_tlbs` callback in
`headers/private/graphics/AGP.h` returns `void`. The Intel provider's
implementation performs a GTT readback and, when available, writes the
chipset flush page; its legacy fallback executes `wbinvd`. Neither path
currently reports a hardware completion/timeout status. Merely changing the
callback type to `status_t` would therefore create a misleading success
contract unless each supported chipset path also has a documented completion
test and bounded failure condition. No such common Intel completion contract
was established by this audit, so the callback ABI has deliberately not been
changed yet.

A separate teardown defect was confirmed and fixed: the manager previously
removed an aperture from its hash table and deleted its object before knowing
whether all bound mappings could be removed. If unbind failed, the destructor
could not keep the object retryable. The manager now calls
`Aperture::DeleteAllMemory()` before removing the aperture from the hash
table. On failure, `unmap_aperture()` returns the error and leaves the
aperture registered, allowing cleanup to be retried while the provider remains
loaded.

Remaining limitations:
- `flush_tlbs` cannot report flush completion or timeout; backing-page
  release still cannot be proven safe when a provider's flush operation fails
  silently.
- External-area bindings are translated with `get_memory_map()`, but this
  interface does not establish an explicit area pin/reference that survives
  caller deletion. Callers must preserve the source area's lifetime until
  successful unbind; a robust manager-owned area reference needs a separately
  designed ownership contract.
- The `agp_uninit()` teardown path is void and cannot propagate an unbind
  failure to the module loader. Module-unload behavior with a persistently
  failing provider remains a lifecycle limitation requiring a broader module
  ownership design.

No build, GART test execution, or hardware validation was performed for this
audit pass.

Gen4 G45 linear-plane surface programming cross-check (2026-12-18)
------------------------------------------------------------------

A targeted reread of the official G45 Volume 3 Display Registers PRM confirms
two requirements relevant to the current Gen4 CPU-only scanout path:

* DSPASURF (MMIO 0x7019C), DSPBSURF (0x7119C), and DSPCSURF (0x7219C)
  are double-buffered flip-trigger registers. When multiple plane registers
  are changed, the corresponding SURF register must be written last so the
  new state takes effect atomically.
* For linear memory, the surface base must be 128 KiB aligned. The register
  also describes the base as a graphics-aperture offset translated through
  the global GTT. The linear panning offset is programmed separately.

The current mode.cpp::set_frame_buffer_registers() ordering writes the
linear offset before the surface register, and the Gen4 scanout validator
rejects framebuffer bases that are not 128 KiB aligned. The existing
IntelLegacyScanoutTest includes aligned and misaligned Gen4 base cases.
This PRM cross-check therefore confirms those two implementation choices;
it does not establish that the full Gen4 mode-set sequence is hardware-safe.

Primary authority:
* Intel 965G Express Chipset Family and Intel G35 Express Chipset Graphics
  Controller PRM, G45 Volume 3: Display Registers, January 2009,
  document 321394-001, sections 2.10.5.8 (DSPASURF), 2.10.6.6 (DSPBSURF),
  and 2.10.8.8 (DSPCSURF):
  https://cdrdv2-public.intel.com/691013/g45_vol_3_register_0_0.pdf

The official PRM supports source-level validation only. The Gen4 test target
has not been compiled or run in this environment, and no physical 965/G35/G45
scanout or modeset test has been performed.
Gen12 CPU scanout dispatch boundary (2026-12-18)
------------------------------------------------

The CPU framebuffer admission dispatch is explicitly restricted to
`INTEL_GROUP_TGL` at generation 12. Alder Lake reports generation 12 in
the graphics generation field but uses display IP version 13 and a distinct
DBUF topology. It must not be selected by a numeric `generation >= 12`
test or inherit the Tiger Lake display validator. The validator itself
already rejected non-Tiger-Lake groups before reading MMIO; the dispatch
has now been tightened as well so the unsupported Alder Lake path is
unambiguously excluded at the top-level admission gate.

The Gen12 test now checks that the Alder Lake model is generation 12 while
remaining outside the Tiger Lake group. This is a classification regression
test; it does not substitute for compiling or executing the test target.

Authority cross-check: upstream Intel i915 review distinguishes display
version 12 DBUF tracker programming from display version 13 defaults, and
the Tiger Lake Xe-LP guide identifies Alder Lake as a separate platform
generation. These sources corroborate the separation, while the exact
Haiku admission policy remains conservative pending Alder Lake PRM review.
References:
* https://lore-kernel.gnuweeb.org/intel-gfx/173470860957.820573.17084111441376527879%40b555e5b46a47/T/
* https://www.intel.com/content/www/us/en/developer/articles/guide/lp-api-developer-optimization-guide.html

No build, unit-test execution, or physical Tiger Lake/Alder Lake test was
performed for this source change.

Gen3 915/945 CPU-raster admission audit (2026-12-18)
---------------------------------------------------

Gen3 remains excluded from the CPU 2D engine. The current engine admission
matrix has no Gen3 scanout validator; its older-generation fallback is not
sufficient evidence that the framebuffer mapping is safe for CPU writes.
This is distinct from the Gen3 GART implementation: the Intel GART provider
has a Generation 3 BAR3 mapping path and rejects physical pages above the
32-bit address limit, but those facts do not validate the display plane's
live base/stride/format state or CPU/GTT coherency.

The Intel 915G/915GV/915GL/910GL datasheet (document 301467-005, February
2005) identifies a 256-KB GTTADR window and describes the GMADR graphics
aperture as a prefetchable range intended to apply USWC/write-combining
semantics. This supports the existence of a WC CPU aperture on the 915
family; it does not establish that every Gen3 model shares the same plane
register layout or that the current Haiku mapping setup correctly applies
the chipset's complete cache/TLB maintenance sequence.

The available 915 datasheet material reviewed in this pass does not provide
a sufficient, model-complete primary-plane register contract for safely
reusing the Gen4+ validator. Gen3 must therefore remain disabled until the
915/945 display register definitions are matched to each supported model
and the 32-bit GTT PTE plus CPU-cache/TLB update sequence is checked against
the corresponding Intel documentation. In particular, do not infer Gen3
plane-size/position behavior from 945-only implementation examples and do
not infer a generic Gen3 PTE format solely from Linux code.

Primary authority:
* Intel 915G/915GV/915GL/915P/915PL/910GL Express Chipset Datasheet,
  document 301467-005, February 2005, sections 9.1.13 (GTTADR) and
  11.3.8 (Graphics Memory Address Ranges):
  https://datasheet.octopart.com/NG82915GL-Intel-datasheet-180114433.pdf

Gen5 Iron Lake global SNBT PTE audit (2026-12-18)
------------------------------------------------

A direct review of Intel's Iron Lake OpenSource HD Graphics PRM, Volume 1
Part 1, document IHD_OS_V1Pt1_3_10, section 6.7, confirms that the global
SNBT and PPSNBT are memory-resident arrays of DWord PTEs, must reside in
unsnooped system memory, use 4-KB-aligned bases, and are programmed through
PSNBBL_CTL / PSNBBL_CTL2. Crucially, the section explicitly delegates the
PTE bit definitions to the separate "SNBT Range" chapter. That PTE definition
is not contained in the reviewed Volume 1 Part 1.

This confirms the existing Gen5 fail-closed decision: the Haiku GART's
Iron Lake writer currently encodes a 36-bit physical address extension and
valid bit, but the complete Intel-defined PTE fields (including the policy
needed for safe CPU framebuffer access) have not been verified. The
similarity to the i965/Linux writer is corroboration, not a substitute for
the missing Intel PTE definition. Do not enable Iron Lake CPU raster by
setting the existing hasAuthoritativePtePolicy predicate true until the
SNBT Range chapter is obtained and its address, valid, cacheability, snoop,
and graphics-data-type fields are reconciled with the implementation.

The mobile Iron Lake path has a second independent blocker: safe GTT unbind
and backing-page release must account for the platform's VT-d-dependent
GPU-idle ordering. Solving the PTE encoding alone will not admit mobile
Iron Lake.

Primary authority:
* Intel OpenSource HD Graphics PRM, Volume 1 Part 1: Graphics Core,
  March 2010, document IHD_OS_V1Pt1_3_10, section 6.7, printed page 107:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/ilk/ilk_ihd_os_vol1_part1r2.pdf

No runtime gate was relaxed in this audit. Gen3 and Gen5 CPU 2D rendering
remain disabled; no build, test execution, or physical hardware validation
was performed.
