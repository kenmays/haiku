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
