Cherryview (CHV) CPU-only 2D scanout qualification
=================================================

Status
------

Cherryview (Braswell, Gen8 graphics) is identified by
`INTEL_GROUP_CHV` and is deliberately not admitted to the CPU-only 2D
framebuffer path. It must not be routed through the Broadwell Gen8 primary
plane validator merely because `DeviceType::Generation()` returns 8.

This review resolves the ambiguity in the Cherryview global-GTT PTE writer
and adds source-level regression coverage. It does **not** enable Cherryview
CPU raster. A complete Cherryview display-plane programming reference and
hardware qualification are still required.

Authoritative Intel material
----------------------------

The public Intel Open Source HD Graphics PRM for Cherry Trail/Braswell,
Volume 5: Memory Views, June 2015, revision 1.0, document reference
`IHD-OS-CHV-BSW-Vol 5-06.15`, is the controlling source for the Cherryview
global-GTT architecture reviewed here (printed pages 23-33):

* The aperture and display accesses always use the Global GTT (GGTT).
* Cherryview GGTT entries are 64-bit (8 bytes per 4 KB page), not the
  pre-Cherryview 32-bit entries.
* The GGTT table size is selected from the Cherryview-specific GGMS field;
  Linux i915's `chv_get_total_gtt_size()` corroborates the PRM-derived
  sizing model.
* The PRM's GGTT PTE diagram is a 64-bit format. It identifies Present as
  the validity bit and states that PTE bits 0 and 1 together define
  validity for aperture/display use; the other PTE attributes are not
  relevant to those accesses.
* The GGTT is stored in graphics stolen memory, and the table is accessed
  through the documented GGTT mapping mechanism.
* The Display/Overlay Engines are distinct graphics-memory clients that
  read display, overlay, cursor and VGA data through the memory interface.

There is an apparent conflict with the separate Volume 2e "GTT Table Format
Change" diagram, which depicts a 32-bit entry with address-extension and
coherency fields. That diagram must not be used to implement the CHV GGTT
writer in isolation: the dedicated Volume 5 Global GTT chapter explicitly
describes the CHV GGTT as 64-bit, 8-byte entries, and separately states that
display/aperture accesses use that table. The current Haiku writer's 32-bit
entry format is therefore not valid for CHV GGTT programming.

The Volume 5 PRM also documents the GGTT size as a function of the
Cherryview-specific GGMS field. Linux i915 independently computes the table
size with `chv_get_total_gtt_size()` and derives the aperture size by
dividing the table byte size by `sizeof(gen8_pte_t)` before multiplying by
the 4 KB page size.

Implementation decision
-----------------------

A previous source change attempted to make the generic Gen8 32-bit PTE
encoding explicit for Cherryview. Deeper review of the dedicated Volume 5
GGTT chapter invalidated that interpretation. The helper and its tests were
removed in a corrective commit.

The GART now rejects Cherryview aperture creation before mapping or modifying
the live GGTT. The current manager stores a `uint32*` table, counts entries
using a 4-byte-per-entry model, and writes one 32-bit word per page. It also
does not implement the Cherryview-specific GGMS table sizing or the
required GGTT update serialization. Continuing with those assumptions could
corrupt adjacent PTEs or fail to map the full aperture.

This is an intentional fail-closed boundary, not Cherryview support. The
generic Gen8+ PTE writer remains for its existing non-CHV targets.

GGTT PTE validity: PRM versus i915 implementation
-------------------------------------------------

A further review of the actual CHV Volume 5 PTE table exposes a semantic
conflict that must be resolved before writing a CHV PTE encoder:

* The CHV PRM Volume 5, printed page 32, labels bit 0 as Present/valid and
  bit 1 as Ignored (R/W), but the explanatory text at the bottom of the same
  page says that bits 0 AND 1 define page validity and that both present and
  writable are required for a 4 KB page to be usable.
* Linux i915's generic Gen8 GGTT encoder in the reviewed upstream source
  returns `addr | _PAGE_PRESENT` and does not set _PAGE_RW/bit 1. The
  adjacent Gen8 page writer stores that value with a 64-bit write.
* Linux's generic Gen8 PPGTT encoder does set both _PAGE_PRESENT and
  _PAGE_RW, but that is a different page-table use and is not proof that the
  GGTT must be encoded the same way.

The normative CHV Volume 5 prose is explicit about the required access
semantics: for a usable GGTT mapping, bit 0 (Present) and bit 1 (R/W) must
both be set. The same section labels the R/W field "Ignored - R/W", then
states that both Present and writable are required and concludes that bit 0
AND bit 1 define validity for aperture/display usage. These statements must
be preserved together; the final explicit validity rule does not permit a
driver to clear bit 1.

The separate Volume 2e GTT Table Entry diagram is a different 32-bit
entry-format description: it assigns bits 2:1 to coherency control and bit 0
to validity. It must not be merged field-by-field with the dedicated 64-bit
CHV GGTT format in Volume 5. In particular, the Volume 2e bit-1 coherency
meaning does not supersede Volume 5's CHV GGTT R/W requirement.

The discrepancy is confirmed in a pinned upstream Linux revision,
rather than inferred from a generic helper in isolation. In Linux commit
d97ae6474ca0411bb8c2696e5764ec946dba43d0:

* `gen8_ggtt_pte_encode()` initializes the 64-bit PTE as
  `addr | GEN8_PAGE_PRESENT` and adds no bit-1 R/W flag
  (`intel_ggtt.c`, lines 247-257).
* The CHV probe selects that same encoder for CHV; there is no CHV-specific
  PTE post-encoding step in this path (lines 965-1017).
* The code explicitly says Gen8+ does not support read-only GGTT mappings
  (lines 501-509), while the CHV PRM says bit 0 AND bit 1 define validity.
* The same revision explicitly enables the stop-machine insertion wrappers
  for CHV (lines 983-1002), confirming that this concurrency workaround is
  part of the CHV GGTT path rather than a BXT-only conditional.

This leaves a normative-PRM-versus-shipping-driver discrepancy: Intel's CHV
Volume 5 says both bits are required, while the pinned i915 CHV path writes
only Present. The source evidence does not authorize Haiku to silently
override the PRM or to copy i915 without qualification. The next resolution
step is a CHV stepping-specific erratum/BSpec clarification or controlled
hardware validation that tests both encodings and read/write behavior.
Until then, the CHV PTE encoder and aperture must remain disabled.

Primary source: Intel CHV/BSW Volume 5, Doc Ref
IHD-OS-CHV-BSW-Vol 5-10.15, printed pages 32-33:
https://kiwitree.net/~lina/intel-gfx-docs/prm/chv/intel-gfx-bspec-osrc-chv-bsw-vol05-memory-views.pdf

Corroborating implementation: Linux i915
`drivers/gpu/drm/i915/gt/intel_ggtt.c`, pinned commit
`d97ae6474ca0411bb8c2696e5764ec946dba43d0`, including the CHV-specific
probe, PTE encoder selection, and stop-machine wrappers:
https://code.googlesource.com/linux/torvalds/linux/+/d97ae6474ca0411bb8c2696e5764ec946dba43d0/drivers/gpu/drm/i915/gt/intel_ggtt.c

Kernel synchronization audit (Haiku implementation)
--------------------------------------------------

The current Haiku GART provider exposes only per-page bind/unbind callbacks
and a separate flush_tlbs callback in agp_gart_bus_module_info. The generic
AGP/GART manager's BindMemory() and UnbindMemory() methods perform a sequence
of page callbacks followed by one flush. There is no provider callback that
brackets the complete update transaction, and there is no provider/accelerant
shared aperture-access lock in the public private AGP interface.

The Intel accelerant's CPU raster implementation writes directly through
intel_shared_info::frame_buffer. The four exported CPU hooks are
intel_screen_to_screen_blit(), intel_fill_rectangle(),
intel_invert_rectangle(), and intel_fill_span(); they do not currently
participate in any GART-provider lock. Locking only intel_bind_page() and
intel_unbind_page() would allow aperture accesses between individual PTE
writes in a multi-page bind/unbind transaction. Locking the entire generic
BindMemory()/UnbindMemory() transaction would still not exclude CPU raster
accesses unless the accelerant participates in the same lock.

Linux's CHV workaround is stronger than a normal mutex: its GGTT insertion
path uses a stop-machine-style rendezvous, and the upstream source explicitly
says CHV fails with concurrent use/update. The historical BXT workaround
explains the ordering requirement: prevent new aperture accesses while PTE
writes are emitted, then perform a flushing read before allowing following
aperture accesses. See the upstream i915 implementation and its rationale:
https://android.googlesource.com/kernel/common/+/805c6d3c19210c90c109107d189744e960eae025/drivers/gpu/drm/i915/gt/intel_ggtt.c
https://lore-kernel.gnuweeb.org/intel-gfx/20170525111648.29308-1-chris%40chris-wilson.co.uk/

Haiku's kernel has SMP inter-CPU-call facilities (smp_multicast_ici() and
SMP_MSG_CALL_FUNCTION), but this is not itself a safe stop-machine API.
smp_multicast_ici() requires the calling thread to be pinned to its CPU;
an asynchronous callback would need to park every other CPU until the
initiator completes the PTE writes and required posted-write drain. The
callback runs in ICI processing context, so it must not sleep, allocate,
take ordinary mutexes, or wait on a semaphore. It also needs a robust
rendezvous protocol for CPU count, ICI availability, nested ICI handling,
interrupt state, and failure/timeout behavior. A naive synchronous broadcast
would deadlock if callbacks wait for a release signal while the initiator
waits for those callbacks to return.

Consequently, no semaphore-only patch is accepted as a substitute for this
hardware workaround. The required next kernel change is a reviewed, reusable
SMP stop/rendezvous primitive (or an equivalent kernel-owned aperture
access protocol) with explicit begin/end semantics. The GART provider must
hold that exclusion across the full PTE update batch, perform the documented
posted-write drain, and only then release CPUs. The CPU raster path must
either use the same kernel-owned aperture read/write critical section or be
proven to be the only possible aperture accessor and routed through that
section. If Haiku cannot guarantee this for every aperture mapping, CHV must
remain rejected.

This audit found no safe one-file driver-only implementation. It is a kernel
SMP/API and graphics-memory ownership change, not just a 64-bit PTE writer.

Cherryview GGTT sizing and stolen-memory decode
------------------------------------------------

The October 2015 Volume 2e GGC register entry (PCI configuration offset
50h-51h) provides the platform register-field authority for the memory
reservation controls:

* GGMS is bits 9:8 in the public Volume 2e GGC entry. That entry lists
  0 as no preallocation, 1 as 1 MB, 2 as 2 MB, and 3 as reserved. However,
  Linux i915's CHV-specific helper applies 1 << (20 + GGMS), yielding 2, 4,
  and 8 MB for encodings 1, 2, and 3, while Volume 5 describes an 8 MB GSM
  table. These sources do not agree on the field interpretation. Do not
  select a GGTT allocation size by combining these statements; resolve the
  discrepancy against a matching CHV silicon BSpec/errata revision or
  validated firmware configuration first. All reserved encodings must be
  rejected.
* GMS is bits 7:3. The CHV decode is not the generic SNB 32 MB multiplier.
  The pinned Linux i915 `chv_get_stolen_size()` implementation uses this
  piecewise mapping:
  - 0x00-0x10: code * 32 MB (0-512 MB).
  - 0x11-0x16: (code - 0x11 + 2) * 4 MB (8-28 MB).
  - 0x17-0x1d: (code - 0x17 + 9) * 4 MB (36-60 MB).
  - Above 0x1d: reserved/unsupported.
  The discontinuity from 28 MB to 36 MB is present in the Linux decode and
  must not be smoothed into a single linear 4 MB progression. This is
  implementation corroboration, not yet a matching CHV stepping erratum or
  independent normative Intel table confirmation.
* The GGC register alone does not supply the physical base of stolen memory.
  The display function's stolen-memory base register and the platform's
  top-of-low-memory rules must also be validated before computing a usable
  range. The GGTT allocation and required guard/popup reservation must be
  subtracted from the total stolen region; subtracting only the legacy 4 KB
  popup, as the current generic helper does, is not sufficient for CHV.


The GMS decode above corrects the earlier draft's 0x11-0x1d range: that
range is not a continuous 8 MB-to-56 MB sequence. The maintained i915
piecewise helper returns 8-28 MB for 0x11-0x16 and 36-60 MB for 0x17-0x1d.
The 8 MB discontinuity at 0x17 is an observable property of the source
implementation and must be retained in any source-derived test vectors.

For the Gen8-style GTTMMADR resource, Linux i915 documents a 16 MB BAR with
the GGTT page-table window at the 8 MB midpoint. Its CHV table size is
derived from GGMS and its aperture size is (table bytes / 8) * 4096, i.e.
the full 4 GB 32-bit virtual aperture for the 8 MB table. This is materially
different from the current Haiku legacy GTTMMADR +2 MB mapping and 32-bit
entry-count arithmetic. A CHV implementation must validate the enumerated
BAR length and mapping attributes before touching the page table.

These register values and sizing rules close part of the research gap; they
do not close the concurrency/lifetime gap. Linux i915 serializes every CHV
GGTT update against aperture access, not merely against another GGTT update.
A mutex used only by bind/unbind calls would therefore be insufficient:
Haiku's CPU raster path would also need to participate in the same exclusion
protocol for every aperture access, or the kernel would need an equivalent
system-wide mechanism. Until that contract exists, PTE updates can race CPU
framebuffer reads/writes and must remain disabled.

Haiku SMP API audit: why the existing rendezvous calls are insufficient
-------------------------------------------------------------------------

A direct source audit of this branch's `src/system/kernel/smp.cpp` and
`headers/private/kernel/smp.h` confirms that Haiku has several SMP building
blocks, but none is a drop-in stop-machine operation for a live GGTT update:

* `smp_cpu_rendezvous(uint32*)` is a reusable counter barrier only when all
  participating CPUs independently reach the same call. It does not send
  IPIs, stop arbitrary CPUs, or guarantee that unrelated CPUs have stopped
  accessing the aperture. Its counter must not be reset until a second
  rendezvous proves every participant has exited.
* `smp_trap_non_boot_cpus()` is a boot-time one-way trap. Non-boot CPUs spin
  on the global `sBootCPUSpin` until `smp_wake_up_non_boot_cpus()` sets it.
  It is not a nestable runtime stop/resume facility and cannot be repurposed
  by a graphics driver.
* `smp_broadcast_ici(..., SMP_MSG_FLAG_SYNC)` waits for each callback to
  return. A callback that parks its CPU until the GGTT writer releases it
  therefore deadlocks the synchronous sender: the sender waits for callback
  completion while the callback waits for the sender's release.
* `smp_multicast_ici()` requires the calling thread to be pinned to its CPU.
  Its callbacks execute through the ICI interrupt path. The asynchronous
  variant avoids the synchronous-callback deadlock only if the initiating CPU
  is excluded from the parked callback set; it does not by itself establish
  a safe protocol for CPUs with interrupts disabled, nested ICI activity,
  timeouts, CPU topology changes, or callbacks interrupted while kernel locks
  are held.

A possible kernel design is a dedicated, kernel-owned rendezvous API with
explicit `begin`/`end` and a narrowly defined critical-section contract.
The initiator would pin itself, acquire a global rendezvous serialization
primitive, snapshot the participating online CPUs, dispatch a non-allocating
IPI callback to every other participant, and wait with a bounded timeout for
all acknowledgements. The callback would acknowledge arrival and spin only
on an atomic release state; it must not acquire ordinary locks, allocate,
sleep, or touch the aperture. The initiator would then perform only the
pre-approved non-blocking GGTT writes and required posted-write drain, publish
release, and wait for every callback to leave before dropping serialization.
Failure to obtain every acknowledgement must abort before the first PTE write.
This is a design outline, not an implementation: architecture interrupt
semantics, CPU hotplug, debugger/NMI behavior, watchdog policy, and all
kernel-lock interactions require a kernel review.

Even such a rendezvous only excludes CPUs while it is held. It does not
automatically make the generic aperture safe. The GART interface currently
has per-page `bind_page`/`unbind_page` callbacks and a separate
`flush_tlbs` callback; it has no begin/end transaction hooks. The Intel
accelerant's direct CPU raster accesses likewise do not acquire a common
kernel-owned aperture access gate. A complete solution must define ownership
and lifetime for every mapping of the aperture, provide an access protocol
used by every CPU raster reader/writer, and prevent new accesses while a
GGTT update transaction is active. A lock in the GART provider alone cannot
establish that property.

Implementation decision
-----------------------

Do not implement the proposed IPI parking protocol in the Intel driver, and
do not use the boot-time rendezvous functions as a workaround. The change
belongs in the kernel SMP API and graphics/GART ownership contract, with
architecture review and stress tests. Until that kernel API exists and all
aperture access paths use it, the existing Cherryview aperture rejection is
the only defensible behavior.

Display-engine findings and remaining blockers
----------------------------------------------

The public CHV Volume 2e reference found in this review is a GT/memory and
command-reference volume; it is not a complete display-engine programming
manual. The following distinctions are corroborated by maintained Linux
i915 code and historical Intel-gfx integration patches, but are not treated
as substitutes for Intel's platform-specific display BSpec/PRM:

* Cherryview's display block is VLV-derived, with the additional Pipe C.
* Cherryview uses the VLV primary-plane format set and VLV minimum-CDCLK and
  alignment policy.
* The primary plane uses the i965-style plane programming functions because
  Cherryview is display version 8, but it has platform-specific behavior
  (including Pipe B reflection and Pipe C/PSR differences).
* Cherryview's three-pipe topology cannot be represented by the current
  ValleyView two-pipe invocation of the legacy scanout validator.
* The driver maps the south display register blocks at the ValleyView
  display-base offset for both VLV and CHV. This does not, by itself, prove
  the full primary-plane layout or safe programming sequence.

Before CPU raster can be enabled, obtain or verify the Cherryview display
register programming reference for:

1. Primary-plane control, surface/base, stride, linear offset, size and
   position fields for pipes A, B and C.
2. Supported primary-plane pixel formats and the exact format encodings.
3. Linear/tiled selection, rotation/reflection restrictions, and required
   surface alignment.
4. Which planes and pipes can be active simultaneously, and how each
   primary plane maps to its pipe.
5. Required display power-well and clock state while reading plane registers.
6. GGTT/display-fetch coherency and ordering for CPU writes through the
   aperture, including the required posting/flush operation.
7. VT-d/IOMMU and GGTT update/unbind ordering for Cherryview. Linux i915 serializes CHV GGTT updates against aperture access because concurrent use/update fails; Haiku has no equivalent CHV-specific serialization in this manager.

The GART now explicitly rejects Cherryview aperture creation before touching its GGTT. The present engine gate admits ValleyView explicitly but does not include
`INTEL_GROUP_CHV`; the Broadwell-only Gen8 branch also excludes it. Keep that
fail-closed behavior until a Cherryview-specific validator is implemented
and tested. Do not broaden the existing VLV validator to three pipes by
assumption.

References
----------

* Intel, *Intel Open Source HD Graphics PRM, Cherry Trail/Braswell,
  Volume 5: Memory Views*, October 2015, Rev. 1.1,
  IHD-OS-CHV-BSW-Vol 5-10.15, especially pp. 32-33 (GGTT PTE semantics).
  https://kiwitree.net/~lina/intel-gfx-docs/prm/chv/intel-gfx-bspec-osrc-chv-bsw-vol05-memory-views.pdf

* Intel, *Intel Open Source HD Graphics PRM, Cherry Trail/Braswell,
  Volume 5: Memory Views*, June 2015, Rev. 1.0,
  IHD-OS-CHV-BSW-Vol 5-06.15, pp. 23-33.
  https://www.x.org/docs/intel/CHV/intel-gfx-prm-osrc-chv-bsw-vol05-memory-views.pdf

* Intel, *Intel Open Source HD Graphics PRM, Cherry Trail/Braswell,
  Volume 2e: Additional Command Reference Information*, October 2015,
  Rev. 1.1, IHD-OS-CHV-BSW-Vol 2e-10.15, pp. 4-5. Its GTT-entry diagram
  differs from Volume 5's dedicated Global GTT chapter and must not be
  applied as the CHV GGTT layout without reconciling the discrepancy.
  https://kiwitree.net/~lina/intel-gfx-docs/prm/chv/intel-gfx-bspec-osrc-chv-bsw-vol2e-commandreference-additionalinformation.pdf

* Intel, *Intel Open Source HD Graphics PRM, Cherry Trail/Braswell,
  Volume 12: Display*, October 2015, Rev. 1.1,
  IHD-OS-CHV-BSW-Vol 12-10.15. The public volume's contents cover legacy VGA
  and display audio, not modern primary-plane MMIO tables.
  https://kiwitree.net/~lina/intel-gfx-docs/prm/chv/intel-gfx-bspec-osrc-chv-bsw-vol12-display_0.pdf

* Linux i915 `i9xx_plane.c`: Cherryview selects the VLV primary format set,
  i965 plane functions, VLV minimum-CDCLK and alignment handling, and
  platform-specific Pipe B rotation behavior.
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/i9xx_plane.c

* Linux i915 `intel_gtt.c`: Cherryview-specific PPAT/snoop handling and
  comments describing which GGTT accesses do not snoop.
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/intel_gtt.c

* Intel-gfx Cherryview bring-up discussion: display block based on ValleyView
  with Pipe C added. This is historical implementation corroboration, not
  the normative register authority.
  https://www.mail-archive.com/intel-gfx%40lists.freedesktop.org/msg36537.html
