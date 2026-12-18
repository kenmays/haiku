AGP (and PCI-express) Graphics Address Re-Mapping Table
=======================================================

The GART is an IO-MMU allowing the videocard and CPU to share some
memory. Either the CPU can access the video RAM directly (“aperture”),
or the video card can access the system RAM using DMA access.

The GART converts between physical addresses and virtual addresses on
the video card side. Of course, the CPU must then map these physical
addresses in its own address space to use them (using the MMU).

The GART works as you’d expect from an MMU. It has a page table (called
GTT) in RAM and walks it to figure out mappings. Since there cannot be
page misses (that would require exception handling on the GPU side),
access to missing pages are instead sent to a dedicated “scratch” page
which is not used for anything else.

Our driver implements the GART and GTT for Intel graphics card only, so
far. Since our videodrivers are only doing modesetting, they do not need
much support and other drivers implemented GTT management directly on
their own (it is usually enough to make the framebuffer accessible to
the CPU). However, this could be generalized into a more flexible iommu
bus protocol.


Mapping lifetime and teardown
-----------------------------

A successful ``bind_aperture()`` call creates GART translations for the
physical pages backing the supplied address range or area. The caller remains
responsible for keeping that backing memory alive and stable until
``unbind_aperture()`` succeeds. In particular, an area supplied to
``bind_aperture()`` must not be deleted, resized, or otherwise have its pages
reclaimed while its GART mapping is active. The current interface does not
take an area reference or pin its pages on the caller's behalf.

A failed ``unbind_aperture()`` or ``unmap_aperture()`` must be treated as a
live mapping: the caller must retain the backing memory and retry cleanup.
The manager keeps the aperture registered when unmapping fails, and module
uninitialization now propagates cleanup errors rather than silently unloading
with mappings still active.

The bus-module ``flush_tlbs()`` callback currently returns ``void``. This
prevents the manager from distinguishing a completed hardware translation
flush from a timeout or other provider failure. Providers must not interpret
the callback's return as evidence of hardware completion; a future interface
revision should return ``status_t`` and define provider-specific completion
and timeout semantics before callers rely on it for memory reclamation.


Aperture lookup synchronization
--------------------------------

The manager currently holds its global aperture-table lock while acquiring
an aperture's lock and performing the corresponding operation. This closes
the lookup-to-lock lifetime race with concurrent ``unmap_aperture()`` and
module teardown. The tradeoff is coarse serialization: operations on distinct
apertures are serialized as well. Replacing this with per-aperture references
or another lifetime-safe handle scheme would require a separate design and
must preserve the global-table-to-aperture lock ordering.
