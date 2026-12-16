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


## Gen2 aperture-size decoder cross-check

The aperture-size selection is independent of GMS and is now cross-checked against the chipset register definitions:

- **830M:** Intel 830 Chipset Family Datasheet, Order Number 298338-003, section 4.5.1.33 (APSIZE, Device 0, offset B4h), documents the aperture sizing controls and states that APSIZE is read-only when the 830M/830MG internal graphics device is used. The same chipset's GMCH control register contains the GMEMS selection used by the Gen2 driver path. Linux's intel_gtt_mappable_entries() reads I830_GMCH_CTRL and selects 64 MiB when I830_GMCH_MEM_MASK equals I830_GMCH_MEM_64M, otherwise 128 MiB. This corroborates the Haiku MEMORY_MASK / i830_FRAME_BUFFER_64M decision; it is not a replacement for the Intel register definition.
- **845G/GL/GV:** Intel 845G/GL/GV GMCH Datasheet, Order Number 290746-002, section 3.5.1.15 (GC, Device 0, offset 52h), explicitly defines GC.GMEMS[0]: 0 selects a 128 MiB GMADR aperture and 1 selects 64 MiB. GC.GMS[6:4] independently selects the stolen-memory allocation. The aperture must therefore never be inferred from GMS.
- The 845 datasheet also defines APSIZE at Device 0 offset B4h and ATTBASE at B8h. ATTBASE describes the chipset's AGP aperture translation table in main SDRAM; it must not be conflated with the integrated graphics GTT register programmed through Haiku's PAGE_TABLE_CONTROL path.

The current determine_gtt_size() Gen2 branch uses the MEMORY_MASK selection for the 830M 64 MiB case and otherwise selects 128 MiB. This agrees with the documented 830/845 GMEMS aperture selection as represented by the existing shared Gen2 register constants and with the historical Linux Gen2 aperture decoder. The code does not yet independently read the PCI BAR length and compare it against this decoded value; that remains a worthwhile defensive consistency check before the aperture is mapped.

### Remaining Gen2 blockers

1. Confirm the exact physical placement and ownership of the integrated GTT PTE table on both 830M and 845G, and reconcile the PAGE_TABLE_CONTROL register with the separate 845 ATTBASE AGP translation-table register.
2. Establish the 830M local-memory-only RDRAM channel size and address map from Intel's register documentation before supporting that mode.
3. Prove the GTT cache attributes, CPU mapping attributes, scanout surface layout, and teardown/quiescence requirements before enabling Gen2 CPU rendering.
4. Add a runtime check that the decoded aperture size agrees with the actual GMADR BAR length where the PCI interface exposes a reliable length.

No code behavior was changed by this audit. No build, unit test, emulator, or physical-hardware validation is claimed. CPU-only 2D rendering policy remains in force; GPU BLT/BCS remains disabled.


## 830M local-memory-only mode: new lead, not yet enabled

The legacy Linux Intel AGP register header identifies an 830M MMIO register named RDRAM_CHANNEL_TYPE at offset 0x03010. Its decoder uses ND = bit 5 and DDT = bits 4:3, with a DDT size table of {0, 16, 32, 64} MiB, and computes local memory as (ND + 1) * DDT_size. The corresponding historical AGP code reads this byte from the mapped graphics MMIO range when GCC1.GMS selects local-memory-only mode. This is useful implementation evidence, and it explains why simply treating the mode as 1 MiB is wrong.

However, the reviewed Intel 830 chipset datasheet sections so far establish the GMS encoding and identify the graphics/MMIO register ranges, but have not yet yielded an authoritative definition of the RDRAM_CHANNEL_TYPE MMIO register, its bit fields, or the addressability/ownership of the resulting local memory. Linux's register header and code are corroboration only, not authority under this project's documentation rule. The current B_NOT_SUPPORTED rejection must therefore remain. Do not read offset 0x3010 or allocate from the computed size until the Intel register definition and physical mapping are confirmed.

Sources for the cross-check:
- Intel 830 Chipset Family Datasheet, Order Number 298338-003, Device #0 configuration register table (GCC0 at 50h, GCC1 at 52h) and Device #2 register table (GMADR/MMADR ranges): https://e-nexty.dxp.nexty-ele.com/en/product_files/download?lc_code=ja&maker_code=INT&product_file_id=705503&product_id=2425659&product_part_number=82830MP
- Historical Linux Intel AGP register definitions (RDRAM_CHANNEL_TYPE=0x03010, ND/DDT masks): https://kernel.googlesource.com/pub/scm/linux/kernel/git/mricon/linux/%2B/refs/heads/b4/docs-pgp-guide/drivers/char/agp/intel-agp.h
- Historical Linux GTT code that reads the register and computes local-memory size: https://cos.googlesource.com/third_party/kernel/%2B/4c5f830c4c9d4f19c1eef356c0cd322b46d695c9/drivers/char/agp/intel-gtt.c

No implementation change was made for local memory. Build and runtime validation remain outstanding; Gen2 CPU rendering stays disabled and GPU BLT/BCS stays disabled.


## GTT backing memory versus the CPU PTE-update aperture

This pass found a critical distinction that must be resolved before the Gen2 GTT path is considered safe:

- The Intel 830 family datasheet defines Device 0 ATTBASE (offset B8h) as the base of the AGP graphics-aperture translation table in main DRAM. It is the AGP/host aperture translation mechanism, not proof of the integrated graphics device's GTT backing base. For the 830M/830MG integrated graphics configurations, ATTBASE is read-only; on the 830M configuration described in the datasheet, the AGP aperture interface has no functionality. Do not substitute ATTBASE for the integrated GTT's PGTBL_CTL.
- Intel's 810 Chipset PRM (Order Number 298026-001), section 4, describes a distinct integrated graphics translation-table update aperture at MMIO offset 10000h-1FFFFh. It is write-only, each aligned dword updates a PTE for one 4 KiB page, and writes through this aperture invalidate the corresponding internal translation-cache entry. The backing GTT itself resides in system memory and is addressed by PGTBL_CTL. The PRM explicitly requires the memory manager to use the MMIO update range to maintain coherency; directly writing the backing DRAM table is not equivalent.
- The current Haiku `intel_map()` reads the Gen2-family `PAGE_TABLE_CONTROL` value into `gtt_physical_base`, then maps that physical address with `AreaKeeper::Map()` and stores the resulting direct mapping in `gtt_base`. The fallback path, only when that register value is zero, instead points at `MMIO + i830_GTT_BASE`. Thus the two paths expose different access mechanisms: direct backing-memory writes versus the MMIO PTE-update aperture. The later `set_gtt_entry()` writes through `gtt_base`, so this difference is behaviorally significant.

The 810 PRM is not a substitute for the 830M/845G chipset-specific PRM. The 830 family datasheet reviewed here documents ATTBASE and the GMCH aperture, but does not in the sections found define the integrated GTT PTE-update aperture or explicitly confirm that the 810 MMIO offset and coherency semantics carry over unchanged to 830M and 845G. Therefore this is recorded as a high-priority unresolved issue, not yet as a proven 830/845 defect or a ready-to-apply patch.

### Required correction path

1. Locate the 830M/845G integrated graphics programming reference that defines PGTBL_CTL, the PTE-update window, PTE write semantics, and translation-cache invalidation.
2. If those documents confirm the 810-compatible aperture, split the current state into (a) the physical GTT backing base programmed into PGTBL_CTL and (b) the MMIO PTE-update aperture used for all `set_gtt_entry()` writes. Do not map the backing table and write it directly unless Intel explicitly permits that access path and defines the required invalidation sequence.
3. Remove the current zero-register fallback ambiguity by validating the expected PGTBL_CTL backing address and independently mapping the documented PTE-update aperture. A zero or invalid backing base must fail closed unless a chipset-specific BIOS handoff rule is proven.
4. Add tests for address decoding and aperture bounds; runtime validation must include a PTE readback and translation test on supported hardware or a faithful chipset model.

The GTT backing-table size calculation and the number of aperture PTEs remain separate quantities. This finding does not change the existing GMS/GTT-overhead arithmetic, but it means the current Gen2 table write path cannot yet be approved. No source code was changed in this pass. No build, unit test, emulator, or physical-hardware validation is claimed. Gen2 CPU rendering remains disabled; GPU BLT/BCS remains disabled.


## Gen2 GTT update mechanism: authoritative adjacent-family evidence and code-path consequence

A focused follow-up found the exact Intel description of the GTT update alias in the Intel 810 Chipset Family PRM, Order Number 298026-001, section 4, “Graphics Translation Table Range Definition”:

- MMIO offset range `0x10000–0x1FFFF`, write-only, aligned dword/qword accesses.
- The range is an alias that allows the memory manager to update the GTT; each page-table write invalidates the corresponding internal translation-cache entry.
- The backing GTT resides in system memory and its base is programmed through `PGTBL_CTL`; despite the backing table being directly CPU-addressable, the PRM says updates must use the alias to preserve coherency.
- One dword PTE maps one 4 KiB logical page. The PRM's 64 MiB example has 16K entries and a 64 KiB backing table.

The 830M/845G evidence is now stronger than a generic analogy: Linux's i8xx GTT implementation explicitly selects the i8xx driver for PCI IDs 830M (`0x3577`) and 845G (`0x2562`), maps the graphics MMIO BAR, and sets its GTT update pointer to `MMIO + 0x10000`. The historical 830/845 AGP implementation likewise uses the PGTBL_CTL value as the backing-table bus address while programming entries through the MMIO alias. These are implementation corroborations, not a substitute for a chipset-specific 830M/845G PRM, but they show that the two addresses have distinct roles in the established i8xx driver model.

### Haiku source finding

In `src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`, `intel_map()` currently:

1. Reads `PAGE_TABLE_CONTROL` into `gtt_physical_base`.
2. Maps that backing physical address as `gtt_base` using `AreaKeeper::Map()`.
3. If the register is zero, changes `gtt_physical_base` to `MMIO + i830_GTT_BASE` and maps that alias as if it were the backing table.
4. `set_gtt_entry()` writes through `gtt_base`.

Therefore the normal path writes PTEs directly into backing system memory, bypassing the documented cache-coherent update alias. The zero-register fallback, by contrast, writes through the alias but mislabels its address as the backing table. This is not merely a logging issue: the two paths have different hardware semantics. The old fallback comment cites i865 behavior, but it should not be treated as a general way to infer or fabricate a backing-table address.

### Safe implementation direction

For the i8xx family, retain the `PGTBL_CTL`-derived backing physical address as separate state for validation/diagnostics, but direct all CPU PTE writes through a separately mapped MMIO alias at the documented PTE update offset. Do not map the backing table as the write target. Validate that the MMIO BAR covers the entire update aperture and that the update window is correctly aligned before using it. Fail closed on an invalid/zero backing base unless a documented chipset handoff rule proves that case is valid; do not silently substitute the alias address for the backing base.

The Intel 810 PRM directly proves the alias semantics for 810; the 830M/845G application is corroborated by the shared i8xx Linux implementation and chipset family. Before broadening the code change to all `INTEL_FAMILY_8xx` devices, check each supported 85x/865 variant's programming reference and the existing Haiku family classification. This pass records the concrete defect and implementation direction but does not change source code yet. Build, tests, emulator, and physical-hardware validation remain outstanding. Gen2 CPU rendering stays disabled; GPU BLT/BCS stays disabled.

References:
- Intel 810 Chipset Family PRM, Order Number 298026-001, section 4, GTT Range Definition: https://downloads.bl4ckb0x.de/download.intel.com/design/chipsets/manuals/29802601.pdf
- Linux i8xx GTT setup (`i830_setup()` maps MMIO and selects `reg_addr + I810_PTE_BASE`): https://cos.googlesource.com/third_party/kernel/+/refs/heads/main-R125-cos-6.12/drivers/char/agp/intel-gtt.c
- Linux i8xx chipset table associates 830M and 845G with the i8xx GTT driver: https://cos.googlesource.com/third_party/kernel/+/67d1c0a25c05e2105d12abd9c0172d2d5c0e7654/drivers/char/agp/intel-gtt.c
- Historical Linux 830/845 implementation obtains backing address from PGTBL_CTL and separately maps the MMIO PTE window: https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/+/linux-2.5.54/drivers/char/agp/intel-agp.c



## Historical Gen2 MMIO-window bounds cross-check

A second historical Linux source review narrows the MMIO mapping question without
turning it into a chipset specification. The Linux 2.5.54 i830/845 AGP setup
maps 128 pages (512 KiB) starting at the MMIO BAR, reads the backing-table
base from PGTBL_CTL, and keeps the table's physical base separate from the
MMIO register mapping. Its GTT update pointer is the MMIO mapping plus
I810_PTE_BASE (0x10000). The implementation is available at:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/+/linux-2.5.54/drivers/char/agp/intel-agp.c

This establishes that the historical driver expected the MMIO mapping to
cover substantially more than the 64 KiB alias range specified by the 810
PRM, and that its mapping was large enough to contain a 128 KiB update
window beginning at 0x10000. It is still implementation evidence: mapping
512 KiB does not, by itself, prove that every byte through 0x2ffff is a
valid PTE-update alias on both 830M and 845G. The exact Gen2 decode length
and allowed access widths must still come from the 830M/845G graphics
programming reference.

The same historical source's aperture-size table comments that 64 MiB mode
still requires a 128 KiB GATT allocation, while its active entry count is
16,384. This is a warning not to conflate (a) the number of active PTEs,
(b) bytes occupied by those dword PTEs, and (c) the allocator's backing
allocation order. Haiku currently computes a 64 KiB PTE array for a 64 MiB
aperture and maps exactly that amount from PGTBL_CTL. The historical
allocation-order comment is not sufficient authority to change Haiku's
mapping or stolen-memory arithmetic, but it must be reconciled before the
Gen2 table allocation is declared complete.

### Implementation decision

Do not patch the Gen2 update path based only on the 810 alias's 64 KiB range
or on Linux's 512 KiB MMIO mapping. Before changing source, obtain a direct
830M/845G register definition for the update aperture's extent and the
backing GTT allocation size. Until then, the current direct-backing write
path remains a documented risk, not an approved implementation. The
zero-register fallback remains suspect and must not be generalized.

No source code changed in this pass. No build, test, emulator, or physical
hardware validation is claimed. Gen2 CPU rendering remains disabled and
GPU BLT/BCS remains disabled.


## Gen2 64 MiB aperture: active PTE bytes versus backing GATT allocation

A historical Linux i830/845 implementation exposes a sizing distinction that the current Haiku path does not model. Its aperture-size table uses 16,384 active entries for the 64 MiB aperture, but explicitly comments that the 64 MiB mode still requires a 128 KiB GATT allocation. The same source gives 32,768 active entries for the 128 MiB aperture. The 64 MiB case therefore has 64 KiB of active dword PTE payload but a 128 KiB backing allocation requirement in that implementation. See the historical i830 table and initialization code:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/+/linux-2.5.54/drivers/char/agp/intel-agp.c
A later Linux copy retains the same explicit 64 MiB/128 KiB comment:
https://android.googlesource.com/kernel/tegra/+/bfd4e66b8d0dfcdbe3f5ccff45757f098bdbb26e/drivers/char/agp/intel-agp.c

Haiku currently derives gttSize as frameBufferSize / 1024, maps that many bytes from the PGTBL_CTL backing address, and derives gtt_entries as gttSize / sizeof(uint32). In 64 MiB mode that yields a 64 KiB mapping and 16,384 entries. The active-entry count is consistent with a 64 MiB aperture, but the mapped backing allocation is only half the size expected by the historical i830 implementation. For 128 MiB, both calculations yield 128 KiB and 32,768 entries, so the discrepancy is specific to the 64 MiB mode.

This evidence requires three quantities to be represented independently:
1. aperture page count (aperture_size / B_PAGE_SIZE);
2. active PTE payload bytes (active_entry_count * sizeof(uint32));
3. chipset-required backing GTT allocation bytes.

The MMIO update alias must also be sized independently from all three. The current gttSize variable is doing double duty as both the mapped backing allocation size and the active PTE array size. Do not fix this by simply doubling gttSize: the 830M/845G Intel programming reference must confirm whether the additional 64 KiB is reserved backing storage, required hardware-visible table space, or an artifact of the historical AGP allocator order. In particular, an oversized mapping must not cause Haiku to write past the active PTE count.

### Required source correction after Intel confirmation

Introduce distinct values for gtt_entry_count, derived from the decoded aperture size; gtt_pte_bytes, derived from entry count and PTE width; gtt_backing_bytes, derived from the chipset's documented allocation rule; and gtt_update_window_bytes, derived from the documented MMIO alias extent.

Map the backing range using gtt_backing_bytes, initialize exactly gtt_entry_count entries, and validate that the update alias covers the active PTE byte range. Preserve the existing fail-closed Gen2 CPU-rendering gate until the backing allocation and update mechanism are established from Intel documentation.

This finding is corroborated by Linux historical implementation, not yet proven by a direct 830M/845G Intel PRM citation. No source code changed in this pass. No build, test, emulator, or physical-hardware validation is claimed. CPU-only 2D rendering policy remains in force; GPU BLT/BCS remains disabled.


## Cross-generation Intel PRM check: global GTT versus PPGTT

A review of Intel's Haswell Open Source PRM, Memory Views chapter, provides a useful terminology and sizing cross-check. It distinguishes the global GTT from the per-process GTT (PPGTT): both are memory-resident arrays of DWord PTEs, but the global GTT must be programmed through its hardware-defined GTTADR update range, whereas the PPGTT is programmed directly in memory. The PRM explicitly lists global-GTT sizes of 128 KiB, 256 KiB, and 512 KiB for 128 MiB, 256 MiB, and 512 MiB apertures, respectively; its separate 64 KiB option applies to the PPGTT, not the global GTT.

This is important when evaluating the older Linux i830 comment that 64 MiB aperture mode still reserves a 128 KiB GATT allocation. The Haswell PRM does not prove the Gen2 allocation rule, and its 64 KiB PPGTT option must not be misapplied as evidence that an i830 global GTT can be 64 KiB. It does, however, confirm that Intel treats the global update alias and backing page-table memory as distinct resources, and that table allocation size is a hardware-model property rather than necessarily just active PTE payload bytes.

The current Haiku Gen2 implementation still derives the backing mapping size as aperture_size / 1024 (64 KiB for 64 MiB and 128 KiB for 128 MiB), and writes entries through that backing mapping. The 64 MiB mapping therefore remains unresolved against the historical i830 128 KiB allocation note. Do not simply double the mapping until the 830M/845G programming reference confirms the exact table allocation, addressable entry count, and any reserved entries. Likewise, do not infer the Gen2 update-window length from Haswell's GTTADR layout.

Intel source reviewed:
- Intel Open Source HD Graphics Haswell PRM, Memory Views, “Graphics Translation Tables”: https://cdrdv2-public.intel.com/690966/intel-gfx-prm-osrc-hsw-memory-views.pdf#page=33
- Intel 4 Series Chipset Family Datasheet, section 9.1.10, GTTMMADR: https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/4-chipset-family-datasheet.pdf#page=282

This is cross-generation corroboration only, not direct 830M/845G register authority. No source behavior is changed by this finding. Build, unit-test, emulator, and physical-hardware validation remain outstanding. Gen2 CPU rendering remains disabled; GPU BLT/BCS remains disabled.


## 845G datasheet distinction: AGP ATTBASE is not the IGD GTT update alias

The 845G/GL/GV GMCH datasheet's Device 0 register description identifies ATTBASE at PCI configuration offset B8h as the base of the **AGP Graphics Aperture Translation Table** in main SDRAM. It is used by the GMCH aperture-address translation and GTLB logic. It is not a definition of the integrated graphics device's PTE-update MMIO alias, and it must not be substituted for the IGD GTT base or update-window address.

The same datasheet's memory-system map distinguishes the AGP graphics aperture from the integrated graphics device's GMADR graphics translation window and MMADR register/instruction-port range. This reinforces that similarly named translation structures on the GMCH and IGD must be kept separate in driver analysis.

For this Haiku implementation, the Gen2 path reads the display function's MMIO PGTBL_CTL register at offset 0x2020 and uses that value as the backing-table physical base. The historical Linux i830 path corroborates this as the backing-table base and separately uses the MMIO mapping plus 0x10000 for PTE updates. The 845G ATTBASE register does not resolve the remaining question of the precise 830M/845G IGD update-alias extent or whether the 64 MiB mode needs 128 KiB of backing allocation.

Source reviewed:
- Intel 82845G/82845GL/82845GV GMCH Datasheet, Order Number 290746-002, section 3.5.1.29, ATTBASE (Device 0, B8h); mirror search result: https://studylib.net/doc/8155902/845g-gl-gv-chipset-datasheet
- Intel 82845G/82845GL/82845GV GMCH Datasheet, system memory address map; same document.
- Historical Linux i830 AGP implementation: https://android.googlesource.com/kernel/msm/+/ca7335948e294faf8adf65f2c95ca18ea78540db/drivers/char/agp/intel-gtt.c

This is a clarification of register ownership, not a new Gen2 hardware programming authorization. No source behavior is changed. Do not map ATTBASE as the IGD PTE update aperture. Gen2 CPU rendering remains disabled; GPU BLT/BCS remains disabled. Build, test, emulator, and hardware validation remain outstanding.
