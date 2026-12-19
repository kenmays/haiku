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
