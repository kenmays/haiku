Gen8+ GGTT CPU update access audit
=================================

Scope
-----

This audit checks the current Haiku x86 access primitives and the Intel
provider's CPU-visible GGTT update path. It does not enable Gen8+ devices.

Source findings
---------------

The Intel provider defines its MMIO helpers locally in
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`:

```c
#define write32(address, data) \\
    (*((volatile uint32*)(address)) = (data))
#define read32(address) \\
    (*((volatile uint32*)(address)))
```

The current `set_gtt_entry()` has a Gen8+ address-encoding branch, but the
final store is still:

```c
write32(info.gtt_base + (offset >> GTT_PAGE_SHIFT),
    (uint32)physicalAddress | GTT_ENTRY_VALID);
```

That is a 32-bit store at a four-byte slot stride. It is not a valid Gen8+
GGTT PTE transaction. The existing Gen8+ admission guard must remain active.

The examined Haiku x86 headers expose MSR accessors that take/return
`uint64_t`, but these operate on MSRs, not on the memory-mapped GGTT
aperture. The examined kernel export and x86 CPU headers do not expose a
dedicated `write64()`, `writeq()`, or ordered MMIO-qword helper. A repository
search for those helper names did not find a reusable public/private API.
This is a bounded source audit, not proof that no suitable primitive exists
elsewhere in the tree.

The provider's GTT aperture is mapped through `AreaKeeper::Map()` with
`B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA`; the code does not currently
specify a distinct cache attribute for this PTE-write alias. Separately, the
framebuffer aperture mapping selects write-combining or uncached attributes.
Those framebuffer mapping choices must not be copied to the GGTT PTE window
without platform-specific documentation.

Required implementation contract
--------------------------------

Before adding a Gen8+ writer, establish all of the following for each
supported platform family:

1. The exact CPU-visible GTTADR/GGTT alias address and BAR resource bounds.
2. The required CPU mapping type for the PTE-write alias.
3. The required PTE write width and alignment, including whether a single
   naturally aligned 64-bit CPU store is accepted by the device.
4. Compiler guarantees for emitting one 64-bit store, rather than two
   32-bit stores, on every supported Haiku x86 build target.
5. CPU/device ordering and posted-write completion requirements before
   starting GGTT invalidation.
6. The exact generation-specific invalidation sequence and its completion
   condition.

A C/C++ `volatile uint64` assignment alone is not sufficient evidence for
items 2, 3, or 5. Likewise, two ordered DWord writes must not be substituted
for a QWord transaction unless the matching Intel PRM explicitly permits it.

Kernel/API decision
-------------------

Do not add a speculative global MMIO accessor or alter the shared GART ABI
based only on the current evidence. If the matching Intel PRM requires a
QWord MMIO operation and Haiku has no suitable existing accessor, add a
narrowly scoped kernel MMIO helper with documented width, alignment, mapping,
and ordering semantics. Keep the Gen8+ provider disabled until that helper
and the invalidation completion path are tested.

This finding does not imply that a kernel change is definitely required:
the platform PRM may permit an ordinary aligned 64-bit store through the
correctly mapped alias. That point remains to be established per platform.

Validation still required
-------------------------

* Unit tests for PTE encoding and entry addressing, independent of hardware.
* Compile/disassembly verification that the selected primitive emits the
  required access width.
* BAR-window and aperture-size boundary tests.
* Invalidation ordering and completion tests.
* A real Haiku build and physical tests on representative Gen8, Gen9, and
  Gen12 systems.

Status
------

Source/API audit only. No code path was enabled, no kernel primitive was
added, and no build or physical hardware test is claimed.


GGTT update visibility and invalidation cross-check
---------------------------------------------------

The 8th/9th-generation Core-family datasheet, section 4.10, says the
GTTADR BAR is a PTE-write alias, prohibits direct writes to backing GTT
memory, and states that the device snoops writes to this region to invalidate
cached translations in on-chip TLBs. This is authoritative evidence for the
specific family covered by that datasheet. It does not, by itself, specify
the complete ordering/completion protocol for every GT engine and every later
generation.

The current Haiku `intel_flush_tlbs()` is a legacy sequence: it reads the
last mapped GTT word, executes `sfence`, then writes the chipset flush page;
if no flush page exists it falls back to `wbinvd`. It has no GTCR request,
Gen12 invalidation control, GuC command transport, or completion polling.
The Gen8+ aperture guard therefore protects against both the wrong PTE store
and the wrong invalidation path.

Current Linux i915 GGTT code is useful corroboration for the missing
generation split: it performs a Gen8 GGTT invalidate, then selects GuC CT
invalidation when available, otherwise uses `GEN12_GUC_TLB_INV_CR` for
graphics version 12+, and `GEN8_GTCR` for earlier Gen8+ devices. Its
engine-TLB invalidation code also waits for completion and carries a
Tiger Lake/Alder Lake workaround. This implementation evidence is not a
substitute for the matching Intel PRM/BSpec register descriptions, power
domain requirements, and completion semantics.

A public search of the cited PRM material did not yet establish the full
GTCR/Gen12 register field definitions and timeout/completion requirements
for every intended family. Do not copy Linux register constants or polling
loops into Haiku as if they were official hardware specifications. The
remaining research item is to pin the matching Intel PRM/BSpec sections for
Broadwell through Tiger Lake and Alder Lake-S/P, then compare each exact
register and completion rule with the intended provider state machine.

Relevant references
-------------------

* Intel, 8th and 9th Generation Intel Core Processor Families and Intel
  Xeon E Processor Family, Datasheet Volume 2, section 4.10:
  https://www.intel.ca/content/dam/www/public/us/en/documents/datasheets/8th-gen-core-family-datasheet-vol-2.pdf
* Linux i915, `drivers/gpu/drm/i915/gt/intel_ggtt.c`:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/refs/heads/master/drivers/gpu/drm/i915/gt/intel_ggtt.c
* Linux i915, `drivers/gpu/drm/i915/gt/intel_tlb.c`:
  https://linux.googlesource.com/linux/kernel/git/tip/tip/+/refs/heads/perf/urgent/drivers/gpu/drm/i915/gt/intel_tlb.c


Follow-up: invalidate-domain separation and GGTT alias memory type
------------------------------------------------------------------

A search for Intel invalidation register descriptions exposed an important
naming/domain trap. The 5th-generation platform datasheet's `GFXVTBAR`
register and its `ICC` completion bit describe VT-d remapping hardware
context-cache invalidation. They are not the graphics GT's GGTT page-walk
TLB invalidation interface. Likewise, the 8th/9th-generation datasheet's
`VCOPREMAP` invalidation fields belong to the remapping unit. These
registers must not be used to implement `intel_flush_tlbs()` for the
graphics GART provider.

The 8th/9th-generation processor datasheet does directly establish the
GTTMMADR/GTTADR alias contract: 16 MB combined resource, 2 MB MMIO, 8 MB
GTT alias at +8 MB, reserved space between, writes through the alias, reads
may inspect PTEs, direct backing-GTT writes are prohibited, and writes to
the alias are snooped to invalidate on-chip cached translations. This is a
platform-family-specific register/resource description, not a universal
Gen8+ offset rule.

The current Haiku `intel_map()` maps the legacy GTT window with
`B_ANY_KERNEL_ADDRESS` and does not request an explicit uncached or
write-combining memory attribute for that alias. The Gen8+ guard prevents
that mapping from being used on Gen8+ today. This is an additional blocker:
the replacement provider must choose and document the GGTT alias mapping
type per platform, not inherit the default mapping accidentally.

Linux i915's current GGTT implementation provides useful corroboration of
the hazard: it uses WC for some earlier platforms, but switches away from
WC on Broxton/Gen9-LP and Gen11+ because large WC buffer bursts can be
dropped by the GGTT aperture; its source comments identify uncached mapping
as the alternative. Its invalidation implementation separates the GGTT
invalidate request from engine TLB invalidations, and selects GuC CT,
`GEN12_GUC_TLB_INV_CR`, or `GEN8_GTCR` by capability/generation. This is
implementation evidence, not an Intel PRM substitute.

Do not collapse these into one generic "TLB flush":
* GGTT update visibility / alias snooping;
* GGTT translation-cache invalidation;
* engine-specific TLB invalidation;
* VT-d IOTLB/context-cache invalidation.

Each has a distinct register interface, scope, ordering, power/wake
requirements, and completion rule. Haiku's AGP callback currently returns
void for `flush_tlbs`, so it cannot report a timeout or failed invalidation
to the GART caller. A future provider must either prove a bounded
synchronous completion contract or evolve the API to propagate failure
before claiming a mapping is safe.

Official-source distinction
---------------------------

* Intel 5th-generation Core family Datasheet Volume 2, GFXVTBAR register
  (VT-d remapping unit): this is explicitly excluded as a graphics GT
  invalidation source.
* Intel 8th/9th-generation Core family Datasheet Volume 2, section 4.10
  (GTTMMADR/GTTADR): establishes the alias layout and write/snoop contract
  for that family.
* Intel Cherryview/Braswell PRM, Volume 5, Global GTT, page 32:
  confirms 2^20 GGTT entries, 8-byte PTEs, and MI_UPDATE_GTT QWord slot
  addressing. The CHV/Braswell-specific PTE interpretation remains distinct
  from Broadwell, Kaby Lake, and Tiger Lake.

References
----------

* Intel 8th/9th Generation Core family Datasheet Volume 2, section 4.10:
  https://cdrdv2-public.intel.com/337345/8th-gen-core-family-datasheet-vol-2.pdf
* Intel Cherryview/Braswell PRM Volume 5:
  https://www.x.org/docs/intel/CHV/intel-gfx-prm-osrc-chv-bsw-vol05-memory-views.pdf
* Intel 5th Generation Core family Datasheet Volume 2, GFXVTBAR:
  https://www.intel.co.id/content/dam/www/public/us/en/documents/datasheets/desktop-5th-gen-core-family-datasheet-vol-2.pdf
* Linux i915 GGTT implementation (corroboration only):
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/8a0224da5f808694b1fd0d00e26f0c8dcad179b5/drivers/gpu/drm/i915/gt/intel_ggtt.c
