# Intel 830/845 GART memory sizing audit

## Scope

This note audits the shared `INTEL_GROUP_83x` handling in
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`. It does not enable
Gen2 CPU rendering or change the GART allocation contract.

The Intel 830 family datasheet (Order Number 298338-002) and Intel 845G/GL/GV
datasheet (Order Number 290746-002) are the hardware authorities for the
register encodings below. Linux or other driver implementations are not a
substitute for those chipset specifications.

## Confirmed GMS encodings

The shared `determine_gtt_stolen()` implementation starts with a 1 MiB
`memorySize` default, then overrides it only for recognized encodings:

- `i830_LOCAL_MEMORY_ONLY`: logs that the size is not implemented, then
  leaves the 1 MiB default in place.
- `i830_STOLEN_512K`: selects 512 KiB.
- `i830_STOLEN_1M`: leaves the 1 MiB default.
- `i830_STOLEN_8M`: selects 8 MiB.
- Any unhandled encoding also leaves the 1 MiB default.

That fallback is not valid for all documented configurations:

- The 830 datasheet's GCC1.GMS field defines 010 as 512 KiB, 011 as 1 MiB,
  and 100 as 8 MiB. Encodings 000 and 001 are documented as reserved /
  no-preallocation states; the datasheet does not define either as 1 MiB.
- The 845 datasheet's GC.GMS field defines 000 as no memory pre-allocated,
  001 as reserved, 010 as 512 KiB, 011 as 1 MiB, and 100 as 8 MiB. Other
  encodings are reserved.

Therefore the shared 1 MiB default can report a fabricated stolen-memory
reservation for a zero/no-preallocation or reserved encoding. The 830
local-memory-only case is also not correctly sized by the current code:
the diagnostic is emitted, but the routine continues with the 1 MiB default.

## One-page subtraction is unresolved

The routine returns `memorySize - 4096` for every family. The caller uses
that result both as `gtt_stolen_entries` (the GTT prefix excluded from normal
page binding) and as `aperture_stolen_size` (the prefix reserved from the
GART allocator).

The reviewed 830/845 datasheet material confirms the preallocated graphics
memory sizes, but does not by itself establish why this driver must subtract
one page from each size, whether the page is a hardware-reserved page, or
whether this subtraction is correct for the local-memory-only and
no-preallocation cases. Do not remove the subtraction or replace it with a
different size until the exact memory map, scratch-page convention, and
allocator's reserved-prefix contract are reconciled.

In particular, do not let an unsupported encoding flow through an unsigned
`size_t` subtraction: a future correction must reject or explicitly model
unsupported/zero-sized configurations before subtracting, rather than risk
underflow.

## GMADR aperture size is separate from GMS

The 845 datasheet defines GC.GMEMS independently of GC.GMS: GMEMS selects a
64 MiB or 128 MiB graphics memory aperture, while GMS selects the preallocated
frame-buffer memory size. These are not interchangeable quantities.

The current old-chipset GTT-size path uses a 64 MiB selection for the 830
case when `MEMORY_MASK` matches `i830_FRAME_BUFFER_64M`, otherwise it
assumes 128 MiB for the 8xx family. This needs an explicit per-device audit
against the 830 aperture-size field and the 845 GMEMS bit before changing it.
Do not infer GMADR size from GMS.

## Required follow-up before code changes

1. Resolve the exact 830 local-memory-only sizing source and its physical
   memory layout.
2. Trace why one 4 KiB page is subtracted, including the scratch-page and
   reserved-prefix invariants in the GART allocator.
3. Add a pure, table-driven decoder for 830 and 845 GMS only after all valid,
   disabled, and reserved encodings are represented explicitly.
4. Make unsupported/reserved encodings fail closed; never silently default
   them to 1 MiB.
5. Verify 830 aperture sizing and 845 GMEMS independently of stolen-memory
   sizing, then add tests for all documented encodings.
6. Keep Gen2 CPU rendering disabled until GTT translation, cache attributes,
   linear scanout, and lifecycle are separately proven.

## Validation

This is a source/documentation audit only. No build, unit test, emulator, or
physical-hardware validation is claimed. The CPU-only 2D rendering policy is
unchanged; no GPU BLT/BCS path is enabled.


## GTT geometry validation added

The mapping path now rejects invalid geometry before mapping the GTT: a zero
GTT size, a non-page-aligned GTT or stolen-prefix size, or a stolen prefix
larger than the GTT. This prevents a zero-length mapping or a later scratch
fill/unbind path from operating on an impossible GTT geometry. The entry
counts use `B_PAGE_SIZE` consistently with the kernel page-size contract.

This is a defensive invariant check, not a resolution of the one-page
subtraction. The scratch page is a separate kernel allocation; current code
uses it as the PTE target for non-stolen aperture entries and on unbind.
That use alone does not prove that the stolen prefix must be reduced by one
page. The exact chipset memory map and allocator reservation semantics still
need authoritative confirmation.


## Device-specific stolen-memory decoding

The shared 830/845 decoder has been changed to distinguish the host bridge
IDs. For 845G (bridge 0x2560), GMS=000 now represents zero preallocated
memory, while the documented 512 KiB, 1 MiB, and 8 MiB settings are decoded
explicitly. Other encodings are rejected. For 830M (bridge 0x3575), the
512 KiB, 1 MiB, and 8 MiB encodings are decoded explicitly; the legacy
local-memory-only setting is rejected with B_NOT_SUPPORTED because this GART
path has not established how that local memory is exposed and mapped. Other
encodings are rejected instead of silently assuming 1 MiB.

The stolen-memory decoder now returns a status separately from the byte
count, so a valid zero-sized 845G configuration is distinguishable from an
unsupported/reserved configuration. The existing one-page reduction remains
in place for nonzero allocations; its chipset-level rationale is still not
proven and is not generalized to the zero-sized case.

This change does not add support for 830M local memory, nor does it establish
that CPU rendering is safe on Gen2/Gen3. Build and runtime tests remain
required.


## Gen2 stolen-memory overhead: historical cross-check

A further audit of the legacy Linux Intel AGP implementation found an
important distinction between the one-page popup reservation and the GTT
table reservation. In `intel_i830_init_gtt_entries()`, the older driver
describes `size` as the reserved space (in KiB) at the top of stolen memory.
For pre-G4x chipsets it computes that reservation as the aperture size in
KiB plus another 4 KiB for the BIOS popup area, then subtracts the combined
amount from the documented GMS allocation. The code has explicit 830/845
cases. See the historical implementation:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/will/linux/%2B/85341c61361cc45a9cc0e11c01e8f4479ef460ac/drivers/char/agp/intel-agp.c

The corresponding later Intel GTT implementation documents the Gen2
aperture as 64 MiB or 128 MiB and computes one GTT entry per 4 KiB page.
Each entry is a 32-bit value. Therefore the page-table storage requirement
for those apertures is 64 KiB or 128 KiB respectively; adding the historical
4 KiB BIOS popup reservation gives 68 KiB or 132 KiB of overhead. This is
consistent with the formula used by the legacy AGP implementation, not with
subtracting only 4 KiB.

This is implementation corroboration, not an Intel specification. It does
not by itself prove that Haiku's `gtt_stolen_entries` and
`aperture_stolen_size` have exactly the same meaning as Linux's
`gtt_entries`. In Haiku, the returned value is used as an aperture prefix
that is preserved from normal GART allocation, while the GTT table is mapped
separately through the chipset's GTT/MMIO path. Before changing the formula,
the physical location of the BIOS GTT table, the stolen-memory address
ordering, and the reserved-prefix semantics must be matched against the
830M and 845G documentation and actual initialization sequence.

### Concrete code discrepancy to resolve

For Gen2, `determine_gtt_size()` derives the GTT table byte size from the
selected aperture size (`aperture_size / 1024`), while
`determine_gtt_stolen()` currently subtracts only one 4 KiB page from the
GMS size. The legacy Linux formula indicates that the GTT table bytes plus
the 4 KiB popup reservation must be accounted for when calculating the
portion of stolen memory usable as ordinary graphics aperture pages. If the
Haiku reserved-prefix contract is confirmed to match that layout, the Gen2
calculation should become:

```
usable_stolen_prefix = gms_stolen_bytes - gtt_table_bytes - B_PAGE_SIZE
```

with checked arithmetic and explicit rejection if the GMS allocation is
smaller than the required overhead. Do not apply this formula to the 830
local-memory-only mode or to other generations without their own evidence.

The next code change should first make the aperture/GTT-size input explicit
in the decoder and add table-driven tests for both 64 MiB and 128 MiB
apertures and each supported GMS value. It should not be merged into the
shared all-generation subtraction path.

## Updated validation status

This remains a source/documentation audit only. The historical Linux code is
used as corroboration for the GTT-plus-popup reservation model; it is not
treated as the hardware authority. No build, unit test, emulator, or
physical-hardware validation is claimed. CPU-only rendering policy is
unchanged and GPU BLT/BCS remains disabled.


## Gen2 GTT entry-count and stolen-prefix correction

The follow-up source audit found a second, more fundamental unit error in
`intel_map()`. `determine_gtt_size()` returns the byte size of the GTT
PTE storage (for the 830/845 aperture, aperture bytes divided by 1024).
It does not return a count of 4 KiB pages. Each PTE is a 32-bit dword and
maps one 4 KiB aperture page. Therefore:

- 64 MiB aperture: 64 KiB PTE storage / 4 = 16,384 PTEs.
- 128 MiB aperture: 128 KiB PTE storage / 4 = 32,768 PTEs.

The prior code incorrectly divided the GTT storage byte size by
`B_PAGE_SIZE`, yielding 16 or 32 entries, and compared the stolen prefix
byte count directly with the GTT storage byte count. That comparison used
different units and rejected normal 830/845 stolen-memory configurations.
The corrected code divides GTT storage by `sizeof(uint32)`, divides the
stolen prefix by `B_PAGE_SIZE`, and compares the resulting PTE counts.
The table mapping itself remains `gttSize` bytes.

The Gen2 stolen-memory calculation now subtracts the GTT PTE storage size
and the 4 KiB BIOS popup reservation from the decoded GMS size. This matches
the documented GTT sizing relationship and the historical Intel AGP driver
implementation. It is limited to the 830/845 group; later chipset families
retain their existing sizing path.

### Resulting Gen2 usable stolen prefixes

| GMS allocation | 64 MiB aperture (64 KiB GTT + 4 KiB popup) | 128 MiB aperture (128 KiB GTT + 4 KiB popup) |
|---|---:|---:|
| 512 KiB | 444 KiB / 111 pages | 380 KiB / 95 pages |
| 1 MiB | 956 KiB / 239 pages | 892 KiB / 223 pages |
| 8 MiB | 8,124 KiB / 2,031 pages | 8,060 KiB / 2,015 pages |

The 845G no-preallocation encoding remains a valid zero-sized prefix. The
830M local-memory-only encoding remains unsupported until its RDRAM channel
configuration and physical mapping are implemented from the 830 chipset
documentation. The 830/845 aperture-size selection remains independent of
GMS and must continue to follow the GMCH memory-aperture field.

### Source change

Commit `c6f9714446c4f3cac191991b204a1d9414becaa2` updates
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp` to:
- pass the detected GTT storage size into the stolen-memory decoder;
- subtract GTT storage plus the 4 KiB popup area for 830/845 only, with
  checked subtraction;
- count GTT entries as 32-bit PTEs, not pages of PTE storage;
- count the stolen prefix as 4 KiB aperture pages and validate the two
  counts in the same units.

This corrects the prior geometry check that compared unlike byte quantities.
It does not prove the CPU cache policy, display scanout layout, or full
Gen2 rendering lifecycle. No GPU BLT/BCS path is enabled.

## Validation status after correction

Source was fetched and the updated file was committed through the repository
API. No Haiku build, unit test, emulator run, or physical 830M/845G test was
performed. The Gen2 CPU-rendering safety gate remains in place.
