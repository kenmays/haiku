# Intel 830M / 845G work reimplemented on clean master

## Branch provenance

This work is based directly on the repository's `master` branch at
`432f1a70fba9a42ce2a0332f9940898437748d4b`. It is not a merge or rebase of
the older `work/haswell-0412-2d-foundation` branch. Intel changes are being
ported as discrete changes so current upstream fixes remain intact.

## Changes ported

The Intel AGP/GART implementation in
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp` now includes:

- i830 bridge 0x3575 uses the fixed 128 KiB GTT allocation size.
- i830 PGTBL_CTL is decoded with the 32-bit physical-base mask
  `0xfffff000`. A zero backing-table address fails closed; the MMIO PTE
  update alias is not substituted for the backing address.
- i830 PTE updates use the MMIO alias beginning at offset `0x10000`.
  The alias pointer is computed with byte-address arithmetic because the
  MMIO register pointer is a `vuint32*`; ordinary pointer addition would
  scale the offset by four and address the wrong register window.
- The i830 path checks that the MMIO BAR covers the complete 128 KiB alias
  window and does not attempt software readback of the write-only PTE alias.
- i830 scratch and bound physical pages must be 4 KiB aligned and fit the
  supported 32-bit physical-address range. Bind and unbind offsets are
  checked against aperture and GTT bounds.
- GTT mapping areas are initialized to invalid IDs and partial mapping
  cleanup only deletes areas that were actually created. A detached GTT
  mapping is explicitly released if the later aperture mapping fails, and
  the original mapping error status is propagated to the caller.
- The 830/845 stolen-memory decoder distinguishes bridge 0x3575 from 0x2560.
  The 845G no-preallocation encoding is represented as zero bytes;
  unsupported/reserved encodings fail instead of silently becoming 1 MiB.
  830M local-memory-only mode remains unsupported.
- The 830/845 stolen prefix accounts for the chipset-specific GTT storage
  plus the 4 KiB BIOS popup reservation, using checked subtraction.
  GTT storage bytes, PTE count, and stolen-prefix page count are kept in
  their respective units and validated before the mapping is used.

## Evidence and limits

The Intel 830 Chipset Family datasheet, Order Number 298338-003, is the
primary authority for 830M/830MG functionality and platform configuration.
It covers the GMS encodings, TSEG placement, DRB memory boundaries,
GMADR/MMADR resources, ATTBASE, the 2D engine (section 5.4.4), dual display
pipes (5.4.5), hardware cursor planes and hotspot behavior (5.4.6), and
display/DDC capabilities (5.5). In particular, Intel documents two 64x64
hardware cursors assignable to either pipe, with indexed and true-color
formats. This establishes feature capability, not safe register programming
or driver readiness.

The datasheet's integrated-graphics PCI configuration section does not
provide the register-level PGTBL_CTL/GTT programming detail needed to prove
the i830 GTT backing-table and update-alias implementation. The Intel 810
PRM's GTT update-alias description is adjacent-family evidence; historical
Linux i8xx code corroborates the use of the 0x10000 MMIO PTE-update alias for
830M/845G. Direct 830M register-level documentation is still needed to
close that evidence gap. The implementation therefore remains conservative
and does not enable Gen2 CPU framebuffer rendering or hardware cursor.

Although Intel documents a 2D BLT engine for this chipset, no GPU BLT/BCS
drawing is added: the project policy is CPU-only 2D rendering for every
generation.

The 64 MiB i830 aperture has a documented historical allocation-size
distinction: 128 KiB backing GTT allocation versus 16,384 active PTEs. The
implementation now tracks these separately: storage capacity is 32,768
dwords, while the active entry count is derived from aperture size (64 MiB
means 16,384 4 KiB pages). Aperture sizes that are unaligned, zero, or larger
than the backing table's capacity are rejected. Additional hardware-reserved
entry semantics, if any, still need confirmation from a direct 830M/845G
graphics programming reference; allocation size alone is not treated as the
active PTE count.

## Deliberately not enabled

- Gen2 CPU framebuffer rendering remains gated off pending proof of CPU
  mapping/cache policy, scanout surface format/pitch/layout, and lifecycle.
- Hardware cursor remains disabled for i830 until exact A/B register blocks,
  physical-address constraints, image layout, position encoding, pipe routing,
  and latch/disable sequences are verified.
- No GPU BLT/BCS drawing is introduced. The project policy remains CPU-only
  2D rendering.
- i830-specific Pipe A-before-first-Pipe B modeset sequencing, legacy
  backlight behavior, EDID/DDC, suspend/resume, and reset handling remain
  outstanding.

## Validation

These changes have been committed to the clean branch, but no Haiku build,
unit test, emulator run, or physical 830M/845G hardware test has been
performed in this environment. Do not treat PCI-ID recognition or successful
source commits as proof of working hardware support.
