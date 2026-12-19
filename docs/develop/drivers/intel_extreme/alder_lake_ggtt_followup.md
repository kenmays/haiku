Alder Lake GGTT and CPU scanout follow-up
==========================================

Purpose
-------

Record the next source audit after the Alder Lake kernel-boundary review.
This narrows the GGTT work and prevents Cherryview-specific PTE assumptions
from leaking into Alder Lake.

Platform separation
-------------------

Alder Lake-S and Alder Lake-P are not one display target:

* Alder Lake-S is on the Display IP12 path.
* Alder Lake-P is on the Display IP13 path and has distinct DBUF/MBUS
  sequencing and DBOX credit/workaround requirements.

Neither platform is admitted by the Tiger Lake validator merely because it
shares a broad Gen12 graphics generation label.

GGTT findings
-------------

The current upstream Linux i915 implementation provides useful corroboration
for the Gen8+ GGTT programming model:

* Gen8+ GGTT entries are 64-bit (`gen8_pte_t`).
* The generic GGTT encoder starts with the physical address plus
  `GEN8_PAGE_PRESENT`.
* It sets `GEN12_GGTT_PTE_LM` only when the mapping is explicitly marked as
  local memory.
* The decoder treats bit 1 as the Gen12 GGTT local-memory selector, not as
  Cherryview's disputed R/W interpretation.
* The Gen12 invalidation path uses the Gen12 GuC TLB invalidation control
  register when GuC invalidation is unavailable; the GuC command transport
  is used when supported.

This is an important platform distinction. Do not copy the Cherryview
Volume 5 interpretation of bit 1 into the Alder Lake GGTT writer. Likewise,
do not set the local-memory selector for ordinary system-memory framebuffer
pages. Alder Lake-S/P integrated configurations must be classified by their
actual memory topology and the applicable Intel register/PTE documentation.

The Intel 12th Generation Core Desktop Processor and 600 Series PCH datasheet
addendum describes the global address space as 4GB with 4KB page granularity.
This supports the 4KB global-page model, but it does not replace the matching
Alder Lake graphics PRM chapters for the complete GGTT BAR layout, PTE
attributes, cache policy, or invalidation completion rules.

Implementation requirements before enabling either platform
-------------------------------------------------------------

1. Locate and pin the exact Alder Lake-S and Alder Lake-P PRM/BSpec
   references for GGTT PTE fields, address width, GTTMMADR offsets, page-table
   window bounds, cache policy, and invalidation completion.
2. Audit Haiku's existing Gen8+ GART implementation against those exact
   requirements. Confirm the table is treated as 64-bit, each entry is
   written atomically as required by the platform, and aperture offsets and
   BAR bounds are correct.
3. Confirm the existing Gen12 invalidation implementation uses the correct
   register and completion/polling sequence for the integrated Alder Lake
   variants. A posted MMIO write alone is not proof of completed invalidation.
4. Confirm CPU writes to framebuffer pages become visible to display scanout
   under the chosen GGTT cache policy. The CPU-only raster design does not
   eliminate the need for correct cache maintenance and memory ordering.
5. Keep local-memory mappings disabled unless the detected device actually
   exposes and uses local memory and the exact PTE semantics are implemented.
6. Test system-memory mappings independently on ADL-S and ADL-P before
   enabling display scanout.

Kernel-change decision
----------------------

No new SMP stop-machine API is justified by the current Alder Lake evidence.
The Cherryview GGTT update exclusion requirement is not transferable without
a matching Alder Lake hardware requirement.

A kernel/GART change may still be necessary if the audit finds that the
existing provider cannot express the required 64-bit PTE format, Gen12
invalidation, cache maintenance, or mapping lifetime. That is a concrete
provider-level issue, not a reason to add a speculative global SMP API.

ADL-P display sequence remains separate
---------------------------------------

The i915 ADL-P implementation and BSpec-linked development history establish
that MBUS/DBUF programming depends on active pipes and DDB allocation, and
that the sequence is performed during modeset rather than blindly during
display initialization. The platform also has distinct DBOX credit values
and Wa_22010947358 handling. These facts must be reflected in the Haiku
modeset transaction and recovery path.

Do not run ADL-P DBUF/MBUS programming from a generic Gen12 initialization
routine. Read current pipe state, calculate old/new DDB and MBUS topology,
apply the documented pre/post allocation sequence, and fail closed if the
state cannot be recovered safely.

References and evidence
-----------------------

* Intel, 12th Generation Intel Core Desktop Processor and Intel 600 Series
  Chipset Family PCH Datasheet Addendum, Document 710371-003:
  https://cdrdv2-public.intel.com/710371/710371-003.pdf
  The global address-space discussion states 4GB global VA and 4KB GGTT
  granularity. This addendum is not a substitute for the graphics PRM.
* Linux i915, `drivers/gpu/drm/i915/gt/intel_ggtt.c`:
  https://linux.googlesource.com/linux/kernel/git/torvalds/linux/+/refs/heads/master/drivers/gpu/drm/i915/gt/intel_ggtt.c
  Gen8 GGTT PTE encoder and Gen12 invalidation implementation.
* Linux i915, `drivers/gpu/drm/i915/gt/intel_gtt.h`:
  https://android.googlesource.com/kernel/common/+/7b49f3dd1f49e79352cecf5688286bcf100bf49a/drivers/gpu/drm/i915/gt/intel_gtt.h
  Gen8 64-bit PTE type and Gen12 GGTT local-memory selector.
* i915 ADL-P DBUF/MBUS development history, including BSpec references
  49213 and 49255:
  https://repo.or.cz/drm/drm-tip.git/log/51317434e19788e1c6acce9e108c3da77c4be1f5
* i915 ADL-P DBOX credit and watermark workaround:
  https://lore-kernel.gnuweeb.org/intel-gfx/174412099734.48482.13349865090945666897%40e6b6f09ec485/T/

Status
------

This is a source/documentation audit only. It does not claim a completed
Alder Lake implementation, successful build, or physical hardware validation.
Intel Alder Lake PRMs/BSpec and platform errata remain the authority.


Concrete Haiku provider finding
-------------------------------

The source audit located the shared provider at
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`. Its current data model
stores the mapped GGTT as `uint32*`, computes one entry per 4 KB page, and
`set_gtt_entry()` writes exactly one 32-bit word at
`gtt_base + (offset >> GTT_PAGE_SHIFT)`. The same provider's
`intel_flush_tlbs()` performs a legacy chipset flush-page access (or
`wbinvd` fallback); it does not implement the Gen12 GGTT invalidation
register/GuC command sequence described above.

This is a concrete incompatibility, not merely missing Alder Lake
qualification: Gen8+ GGTT PTEs are 64-bit and occupy eight bytes per 4 KB
page. The present writer therefore uses the wrong entry width and stride.
Cherryview was already explicitly rejected, but the guard was too narrow.
A commit now rejects **all Gen8+ devices** in `intel_create_aperture()`
before mapping or modifying the live GGTT. The rejection remains until a
dedicated 64-bit writer, correct table sizing/window validation, and
generation-specific invalidation with completion semantics are implemented.

This changes the earlier conditional-admission assessment: Broadwell and
later platforms must not be considered operationally enabled through this
shared legacy GART provider merely because display-side validators exist.
The platform-specific display work remains useful, but cannot make the
underlying GGTT mapping safe.

The fix is a fail-closed containment change, not Gen8+ enablement. No build,
automated test, or physical hardware test has been run for this source change.


Gen8+ GTTMMADR window audit
---------------------------

The Gen8+ mapping cannot reuse the legacy `+2 MB` GTTADR calculation.
Intel's 8th/9th Generation Core Processor Families Datasheet, Volume 2,
section 4.10 (GTTMMADR, document page 98 in the published PDF), specifies
a 16 MB combined GTTMMADR resource. MMIO occupies the first 2 MB, the
region from +2 MB through +8 MB is reserved, and GTTADR begins at +8 MB.
The GGTT alias is an aperture through which software writes PTE values;
software must not write the backing GSM table directly.

Intel's Broxton Memory Views PRM, Volume 4, section "Graphics Memory
Address Spaces" (IHD-OS-BXT-Vol 4-05.17), independently describes a 16 MB
GTTMMADR BAR with 2 MB MMIO, 6 MB reserved, and an 8 MB GGTT aperture.
It also distinguishes the GSM backing store from the CPU-visible GTT
modification aperture.

This exposes two additional errors in the legacy provider if it were allowed
to admit Gen8+:

* Its generic later-generation branch calculates GTTADR as GTTMMADR + 2 MB,
  which is not the Gen8+ layout documented above.
* It computes `gtt_entries = gttSize / 4096`, assuming one 4 KB table
  aperture slot per virtual page. With 64-bit PTEs, each 4 KB GGTT page
  consumes an 8-byte PTE in the modification aperture; the number of
  entries is derived from aperture bytes divided by eight, not by 4096.
  The current 32-bit writer also uses a 4-byte stride.

The datasheet and PRM evidence establish the window layout for the cited
platform families, but they do not establish one universal Gen8+ layout for
every Intel device. The new 32-bit-provider admission guard therefore stays
in place. A replacement must select the exact per-platform BAR resource
length, GTTADR offset, aperture size, PTE format, and cache/invalidation
method from the matching PRM/datasheet, rather than generalizing the cited
16 MB layout to all Gen8+ devices.

References:
* Intel, 8th and 9th Generation Intel Core Processor Families and Intel
  Xeon E Processor Family, Datasheet Volume 2, section 4.10, GTTMMADR:
  https://www.intel.ca/content/dam/www/public/us/en/documents/datasheets/8th-gen-core-family-datasheet-vol-2.pdf
* Intel, Broxton PRM, Volume 4, Memory Views, IHD-OS-BXT-Vol 4-05.17:
  https://cdrdv2-public.intel.com/685501/intel-gfx-prm-osrc-bxt-vol04-memory-views.pdf
* Intel FSP Coffee Lake update definitions document GTT size choices
  (2 MB, 4 MB, 8 MB) and the temporary GTTMMADR allocation layout:
  https://github.com/intel/FSP/blob/master/CoffeeLakeFspBinPkg/Include/FspmUpd.h



AGP/GART interface and 64-bit store audit
-----------------------------------------

The public-private Haiku AGP bus-provider contract is declared in
`headers/private/graphics/AGP.h`. It currently provides:

* `bind_page(void* aperture, uint32 offset, phys_addr_t physicalAddress)`;
* `unbind_page(void* aperture, uint32 offset)`; and
* `flush_tlbs(void* aperture)`, which returns no status.

The 32-bit page offset limits a single provider operation to a 4 GiB byte
offset range, but it does not by itself prevent representing a 4 GiB GGTT
virtual aperture. It is not the primary Gen8+ blocker. The interface also
does not expose an explicit batch-begin/batch-end or invalidation-completion
result. A provider can still perform a synchronous invalidation internally,
but it must propagate bind failures and must not return from the flush
callback until the documented hardware completion condition is met. The
callers must be audited to establish their bind/flush ordering and error
handling before changing the provider.

The current Intel provider's `intel_info::gtt_base` is `uint32*`. The
mapping size is currently interpreted as PTE count times 4096, and the
write expression indexes the base by page number. For a 64-bit GGTT
implementation, the internal base must represent 64-bit PTE slots and the
mapping must cover the PTE modification aperture, not the GSM backing store.
Entry count must be derived from the exact platform aperture bytes divided
by eight, with overflow and BAR-bound checks before mapping or writing.

The audited Haiku headers expose the generic `map_physical_memory()`
mapping API but no dedicated x86 `write64()`/MMIO-qword helper in the
examined kernel export or x86 CPU headers. This does not prove that a
properly aligned `volatile uint64` store is unusable on x86-64; it means
the driver must establish the compiler access width, alignment, memory
type, ordering, and device-side acceptance requirements explicitly. Do not
assume that two 32-bit writes are equivalent to one 64-bit PTE update, or
that a C-level 64-bit assignment alone proves the required hardware
atomicity.

The current `intel_map()` still has a generic G4x-and-later branch that
sets the GTT mapping address to MMIO BAR base +2 MB, maps the configured
GTT size at that address, and computes entries as `gttSize / 4096`.
The separate Gen8+ aperture guard prevents this path from being used on
Gen8+ devices. The legacy GTT flush-page and `wbinvd` fallback are not a
substitute for Gen8--11 GTCR invalidation or the Gen12 invalidation
mechanism and completion sequence.

Implementation decision
-----------------------

Do not remove the Gen8+ guard or introduce a speculative qword writer in
this step. The following inputs remain necessary for a correct provider:

1. Per-platform PCI resource and GTTADR offset/length evidence for each
   intended Gen8+ family, including Broadwell, Skylake/Kaby/Coffee,
   Broxton/Gemini Lake, Ice/Comet/Jasper/Tiger Lake, Alder Lake-S, and
   Alder Lake-P. The 8th/9th-generation desktop datasheet and Broxton PRM
   are family-specific evidence, not a universal selector.
2. Matching Intel PRM/BSpec definitions for each PTE format, address bits,
   valid bit, cache attributes, local-memory selector applicability, and
   required store width/alignment.
3. Matching Intel PRM/BSpec invalidation register definitions, ordering,
   polling/completion and power-domain requirements for Gen8--11 and Gen12.
4. An audit of all AGP/GART provider callers to determine whether bind
   failures and flush ordering are handled correctly under the existing
   callback contract.
5. Unit tests for PTE encoding, address bounds, entry stride/count,
   aperture resource bounds and invalidation state transitions, followed
   by a real Haiku build and hardware validation on representative
   platforms.

This step is a source/API contract audit only. The Gen8+ guard remains
active. No Gen8+ PTE writer was added, and no build or hardware test is
claimed.


GART caller ordering audit
--------------------------

The generic consumer in
`src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp` confirms the
existing callback ordering:

* `Aperture::BindMemory()` invokes `bind_page()` once per page and calls
  `flush_tlbs()` after the complete successful batch.
* On a bind failure, it attempts to unbind pages already installed, calls
  `flush_tlbs()`, and returns the original bind error. A rollback failure
  is tracked by retaining the bound-state flag.
* The unbind path calls `unbind_page()` for each page and then calls
  `flush_tlbs()`.

Therefore, the existing interface does provide a natural synchronous
batch boundary at the flush callback. A Gen8+ provider can invalidate once
per batch, but its void flush callback must internally wait for the
hardware-defined completion condition. The interface cannot report an
invalidation timeout or failure to the caller; this is a residual API
limitation that must be handled by a safe provider policy (for example,
leave the device path disabled and emit a diagnostic rather than silently
claiming successful translation changes). The 32-bit byte offset remains
sufficient only while every accepted aperture offset is representable
without truncation; the provider and generic caller need explicit bounds
checks for that contract.


Gen6/7 versus Gen8+ GTTMMADR layout cross-check
------------------------------------------------

The source now has a clearer generation boundary than the earlier generic
"later generation" description:

* The Intel i915 GGTT source explicitly documents a 4 MB GTTMMADR resource
  and GTTADR at +2 MB for Gen6, versus a 16 MB GTTMMADR resource and GTTADR
  at +8 MB for Gen8. This is corroborating implementation evidence, not the
  hardware authority.
* Intel's 5th-generation desktop datasheet (Volume 2, section 3.2.10)
  specifies the 16 MB combined resource, 2 MB MMIO, 6 MB reserved, and
  8 MB GTT modification aperture at +8 MB. Intel's 8th-generation
  S-platform datasheet (Volume 2, section 4.10) independently specifies
  the same 16 MB/+8 MB arrangement.
* The 8th/9th-generation Core-family datasheet independently confirms
  that the aperture is a PTE-write alias and prohibits direct PTE writes
  into backing GTT memory.
* Intel FSP Coffee Lake and Tiger Lake configuration definitions describe
  a GTT aperture-size selection of 2 MB, 4 MB, or 8 MB and reserve the
  combined 2 MB MMIO + 6 MB reserved + selected GTT-size range. FSP is
  useful platform-integration corroboration; it is not a substitute for
  the matching graphics PRM/datasheet.

The current Haiku source's intel_map() correctly uses +2 MB for the
pre-Gen8 legacy layout but its final generic branch still says "G4x and
later" and selects +2 MB. Because intel_create_aperture() rejects Gen8+
before intel_map() today, this is contained rather than an active Gen8+
write. It must be corrected as part of the replacement provider, not by
broadening the current branch and not by simply changing the shared legacy
offset: Gen6/7 and Gen8+ have different resource layouts.

For a 64-bit PTE modification aperture, the addressable GGTT page count is
aperture_bytes / 8, and the represented virtual-address span at 4 KB
granularity is (aperture_bytes / 8) * 4096. Thus the commonly configured
2 MB, 4 MB, and 8 MB PTE apertures represent 1 GB, 2 GB, and 4 GB,
respectively. These are arithmetic capacities, not a claim that every
platform or firmware configuration exposes all three sizes. The provider
must read and validate the actual platform configuration and BAR bounds.

Evidence boundaries:
* The Intel datasheets above directly establish the cited platforms'
  16 MB/+8 MB arrangement.
* The i915 source corroborates the Gen6-versus-Gen8 split.
* Coffee Lake/Tiger Lake FSP definitions corroborate selectable aperture
  sizes, but the exact Alder Lake-S and Alder Lake-P register and BAR
  semantics still require their matching Intel platform documentation.
* No new platform has been enabled by this audit; the Gen8+ admission guard
  remains in force.


PCI BAR enumeration and GTTMMADR resource audit
-----------------------------------------------

The Haiku PCI bus manager's generic-header BAR path was inspected in
`src/add-ons/kernel/bus_managers/pci/pci.cpp`, in
`PCI::_ReadHeaderInfo()` and `PCI::_GetBarInfo()`:

* The generic-header enumerator walks all six BAR slots and advances by two
  slots when a BAR is 64-bit.
* `_GetBarInfo()` reads the low BAR, writes all ones to obtain the size mask,
  restores the original value, and performs the same operation on the high
  BAR half for a 64-bit memory BAR.
* It combines the high and low address and size into 64-bit intermediates,
  computes the BAR size, and stores the high address and high size in the
  adjacent slots of the public `pci_info` structure.
* The Intel GART mapper reconstructs the 64-bit MMIO BAR address and size
  from those slots before calling `AreaKeeper::Map()`. Thus the PCI
  enumeration interface is capable of representing a 64-bit GTTMMADR BAR;
  no new PCI-info ABI is justified by this audit alone.

The GART provider's current Gen8+ guard prevents the legacy mapper from
using the wrong subwindow. The existing legacy bounds check is limited to
Gen3 BAR3 and the pre-Gen8 965/G4x/Iron Lake groups. A replacement Gen8+
provider must explicitly validate all of the following against the actual
enumerated MMIO BAR resource before mapping:

1. The BAR is a memory BAR and has the expected 64-bit or 32-bit type for
   the documented platform.
2. The complete GTTMMADR resource length is sufficient for the platform's
   documented MMIO, reserved, and GTT modification-aperture regions.
3. The selected GTTADR offset plus the configured aperture length does not
   overflow and is wholly contained in the enumerated BAR size.
4. The configured aperture size is decoded from the matching platform
   configuration register, not inferred from the BAR's total length.
5. Address and size reconstruction uses both BAR halves without narrowing
   before the containment check and mapping call.

This audit found no basis for changing the PCI bus manager's BAR enumeration
for Gen8+ GGTT support. It did find that the provider's future Gen8+ resource
validation must be explicit and platform-specific; the current legacy
bounds check must not be treated as covering Gen8+.

Evidence: Haiku PCI bus manager source, `PCI::_ReadHeaderInfo()` and
`PCI::_GetBarInfo()`; Haiku's `pci_info` BAR arrays in
`headers/os/drivers/PCI.h`; and the Intel 8th/9th Generation Core-family
Datasheet Volume 2, section 4.10, which defines GTTMMADR as a combined
resource with a GTT modification aperture at +8 MB for the cited platform.
This is a source audit only; no PCI hardware enumeration or runtime mapping
test was performed.


Additional Intel PRM authority boundary for PTE format
------------------------------------------------------

The public Haswell Memory Views PRM (IHD-OS-HSW, Volume 4) describes the
GTT and PPGTT as arrays of DWord PTEs, one DWord per 4 KB graphics page,
and specifies that the global GTT is programmed through GTTADR. This is
useful primary-source evidence for the pre-Gen8 Haswell format; it must not
be extrapolated to Broadwell or later.

The public Broxton Memory Views PRM (IHD-OS-BXT, Volume 4) documents the
GTTMMADR/GTTADR alias and separately identifies GSM as the backing store
for GGTT entries. It confirms that software writes PTEs through the alias,
not directly into GSM. Its memory-view description does not, by itself,
settle every PTE field or the required CPU store width for every Gen9
platform variant.

The 8th-generation S-platform datasheet, section 4.10, independently
specifies the 16 MB GTTMMADR resource and +8 MB GTTADR offset, and explicitly
states that the alias is the required PTE write path. It does not provide a
complete PTE bit-field definition in that section. Consequently, the Gen8+
provider still requires the matching graphics PRM/BSpec PTE definition and
invalidation details before a writer can be implemented safely. Linux i915
64-bit PTE definitions remain corroboration, not the authority used to
close this gap.

Primary references:
* Intel Haswell Graphics PRM, Volume 4, Memory Views, PPGTT Table Entries
  and Graphics Translation Tables:
  https://cdrdv2-public.intel.com/690966/intel-gfx-prm-osrc-hsw-memory-views.pdf
* Intel Broxton Graphics PRM, Volume 4, Memory Views:
  https://cdrdv2-public.intel.com/685501/intel-gfx-prm-osrc-bxt-vol04-memory-views.pdf
* Intel 8th Generation S-platform Processor Datasheet, Volume 2,
  section 4.10, GTTMMADR:
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8th-gen-processor-family-s-platform-datasheet-vol-2.pdf

This authority review does not enable any additional generation and does
not alter the Gen8+ admission guard.


Platform PRM PTE comparison: Broadwell, Kaby Lake, Tiger Lake
-------------------------------------------------------------

The public Intel graphics PRMs now provide direct primary-source GGTT PTE
format evidence for three separated generations. This narrows the blocker:
the basic 64-bit GGTT slot format is no longer undocumented for these
specific platforms, but it is not one universal low-bit encoding.

Broadwell (Gen8), IHD-OS-BDW-Vol 5-05.15, Volume 5, Memory Views,
section "Gen8 Global GTT", pages 53-55:

* The PRM specifies 2^20 GGTT entries for the 4 GB global VA, with each
  4 KB page represented by an 8-byte PTE.
* The GTTADR alias is the required CPU PTE write path; the backing GSM
  table is not the location software should write directly.
* The MI_UPDATE_GTT page address is shifted to bits 22:3 to select the
  QWord position in the GGTT.
* The PTE diagram and accompanying text specify the Broadwell validity
  treatment as requiring bit 0 AND bit 1. The PRM's PTE diagram labels
  other fields as ignored or reserved; reserved fields must not be
  populated speculatively.

Kaby Lake (Gen9), IHD-OS-KBL-Vol 5-1.17, Volume 5, Memory Views,
section "Global GTT", page 75:

* The PRM specifies 2^20 8-byte entries for the 4 GB GGTT.
* The PTE has the physical address in bits (HAW-1):12, bits 11:1 ignored,
  and bit 0 Present. HAW is 39 for client and 46 for server.
* GGTT entries are accessed by the GPU as uncacheable.
* The GTTADR alias is required for CPU PTE writes; direct writes into the
  backing global GTT memory are prohibited.

Tiger Lake (Gen12), IHD-OS-TGL-Vol 6-5.23, Volume 6, Memory Views,
section "Global GTT", pages 24-25:

* The PRM specifies a flat 4 GB GGTT with 4 KB pages and 8-byte entries.
* The address field is (HAW-1):12, with HAW=39 for client and 46 for
  server. Bit 0 is Present; the table explicitly describes bit 1 as
  ignored. GGTT table entries are accessed by the GPU as uncacheable.
* The manual states that GGTT entries may be updated through GTTMMADR
  or MI_UPDATE_GTT.

Important limits and implementation consequences:

1. A common 64-bit slot size and 4 KB page granularity are now documented
   for these three platform manuals, but the PTE low-bit policy differs:
   Broadwell's published validity rule uses bits 0 AND 1, while Kaby Lake
   and Tiger Lake specify bit 0 Present and bit 1 ignored. Do not reuse
   a single low-bit mask across these platforms.
2. Tiger Lake's cited PRM is not proof for Alder Lake-S or Alder Lake-P.
   The Tiger Lake PTE's bit-1-ignored description does not disprove a
   platform-specific local-memory selector on a different Gen12 product.
   ADL-S and ADL-P still need their own applicable graphics PRM/BSpec.
3. The PRMs establish the GTTADR alias and the QWord index used by
   MI_UPDATE_GTT. They do not, in the cited passages, fully specify the
   compiler-level CPU store primitive, atomicity guarantees for concurrent
   readers, or Haiku's required MMIO mapping attributes. Those remain
   explicit implementation and architecture questions; do not infer that
   two DWord stores are equivalent to a single QWord transaction.
4. The manuals' uncacheable GGTT table-walk property is not a substitute
   for defining CPU-side cacheability of the GTTADR mapping, posted-write
   ordering, or the TLB invalidation completion sequence.
5. A safe implementation should use separate platform PTE encoders with
   tests for valid/invalid encodings, address-width limits, reserved bits,
   and entry offset calculation. It must still keep Gen8+ admission closed
   until the CPU update transaction, invalidation protocol, and BAR window
   validation are implemented and tested.

Primary Intel PRM references:
* Broadwell, IHD-OS-BDW-Vol 5-05.15, Volume 5, pages 53-55:
  https://www.x.org/docs/intel/BDW/intel-gfx-prm-osrc-bdw-vol05-memory_views_0.pdf
* Kaby Lake, IHD-OS-KBL-Vol 5-1.17, Volume 5, page 75:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/kbl/intel-gfx-prm-osrc-kbl-vol05-memory_views.pdf
* Tiger Lake, IHD-OS-TGL-Vol 6-5.23, Volume 6, pages 24-25:
  https://kiwitree.net/~lina/intel-gfx-docs/prm/tgl/intel-gfx-prm-osrc-tgl-vol06-memory_views-rev2.pdf

No code admission change is made by this documentation update. Gen8+ stays
rejected by the shared legacy provider. This is a PRM review and source
documentation change only; no build or hardware test was run.
