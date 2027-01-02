# Navi 48 GTT/GART implementation plan

Status: engineering design and source audit; **not an enabled implementation**.

This document records the hardware/software contract that must be satisfied before the
RDNA4 driver can expose system-memory allocations to the GPU. The current
`HaikuPspVramMemoryProvider` is a VRAM-only provider and must not be relabeled as
GTT support.

## Reference baseline

Navi 48 is an RDNA4/GFX12-class device. The Linux AMDGPU GFX12 GMC implementation
is the reference for page-table format and hub behavior:

- [Linux `gmc_v12_0.c`](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/gmc_v12_0.c)
- [Linux `gmc_v12_1.c`](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/gmc_v12_1.c)

The GFX12.0 GART setup uses 64-bit PTEs (`num_gpu_pages * 8`) and initializes
GART PTE flags with `MTYPE_UC`, executable, and the GFX12 PTE marker. Linux
GMC v12.0 accepts GC IP 12.0.0 and 12.0.1, uses a 48-bit PTE address mask
(`0x0000FFFFFFFFF000`), but restricts DMA addresses to **44 bits** for those
GC revisions. Do not mistake the wider PTE field for a 48-bit DMA capability.
The GFX12.0 PTE layout places valid/system/snooped/execute/read/write in bits
0/1/2/4/5/6, MTYPE in bits 55:54, and the PTE marker in bit 63. The MTYPE
enumeration defines NC as 0 and UC as 3. These definitions are not the
pre-GFX12 layout.

The GFX12.1 path is materially different: Linux uses a 52-bit physical-address
mask and 52-bit DMA width, with different hub topology and additional memory
type/coherency policy. The portable encoder is deliberately GFX12.0-only and now exposes an explicit
IP-version predicate accepting only GC 12.0.0 and 12.0.1, matching Linux GMC
v12.0's supported switch cases. It must not be selected for GC 12.1 or later
revisions that are not explicitly audited.

## Required address domains

The implementation must keep these addresses distinct:

1. CPU virtual address: Haiku kernel mapping used by the CPU.
2. CPU physical/page address: page-frame address returned by the VM/page APIs.
3. PCI DMA/bus address: address valid for the PCI device's DMA engine after
   platform DMA translation/IOMMU handling.
4. GPU virtual address: address allocated from the GPU VM/GART aperture.
5. GPU MC address: address encoded in a GFX12 page-table entry or VRAM access.

No address may be cast or copied between these domains without an explicit,
validated translation step. In particular, CPU physical addresses are not
assumed to equal PCI DMA addresses or GPU-visible addresses.

## Haiku DMA API audit

The current Haiku headers expose the following primitives relevant to system
memory:

- `lock_memory()` / `unlock_memory()` and their team-aware variants for
  retaining pages during device access.
- `get_memory_map_etc()` to enumerate the physical segments backing a locked
  CPU virtual range, with an explicit segment count and overflow status.
- `pci_module_info::ram_address()` to obtain the PCI-bus view of a system
  physical address. It is a translation hook, not a GPU virtual address.
- `B_32_BIT_CONTIGUOUS` for the existing PSP staging allocation, which needs
  a single low-address contiguous range.

The PCI module interface reviewed here does not expose a general
DMA-map/DMA-unmap callback pair. Therefore `ram_address()` alone must not be
described as an IOMMU mapping operation or assumed to allocate/release an
IOMMU translation. Before enabling arbitrary GTT mappings, the platform layer
must establish whether the target Haiku kernel provides a separate supported
IOMMU/DMA mapping service. If it does not, the driver must either add/use a
kernel-supported mapping contract or reject configurations that cannot safely
address the pinned pages.

The PSP staging path now uses `get_memory_map_etc()` and requires exactly one
physical segment covering its full contiguous allocation before translating
the base through `ram_address()`. This is a staging-buffer-specific
constraint; GTT mappings must validate every returned segment and preserve
scatter/gather boundaries.

The portable `ValidateGttDmaSegments()` helper validates translated DMA
segments for page alignment, page-granular sizes, exact total coverage,
address-width bounds, arithmetic overflow, and optional contiguity.
`BuildGttDmaSegments()` now translates each physical page through a supplied
platform callback and coalesces adjacent device addresses; it rejects zero,
unaligned, out-of-width, or unrepresentable translations.

A Haiku adapter, `HaikuGttDmaMapping`, now pins page-aligned kernel buffers
with `lock_memory()`, obtains their physical segments with
`get_memory_map_etc()`, translates every page through
`pci_module_info::ram_address()`, and retains the pin until a successful
`Unmap()`. It uses caller-owned scratch arrays and keeps ownership after an
unlock failure so teardown can be retried. The adapter does **not** allocate
or release IOMMU mappings. On x86/x86_64, Haiku's current PCI implementation
returns the physical address unchanged; this adapter is therefore a direct
DMA-address path, not proof of IOMMU isolation or universal device visibility.
It must remain disabled until the platform/device DMA contract and Navi 48
addressability are established. The portable page-translation builder is
covered by host tests; the Haiku kernel adapter itself still needs a Haiku
target build and hardware validation.

## GART architecture

The planned provider is split into independently testable components:

- **Page pinning**: pin every backing system page for the complete GPU mapping
  lifetime; reject pageable/unpinnable memory.
- **DMA mapping**: the initial Haiku adapter now pins kernel pages and derives
  direct DMA addresses through `ram_address()`. It does not provide an IOMMU
  mapping lifecycle; reject use until the direct-DMA contract, address width,
  and platform visibility guarantees are confirmed.
- **GPU VA allocator**: reserve aligned GPU virtual ranges with overflow,
  aperture-boundary, and overlap checks. A portable fixed-storage first-fit
  allocator now exists in `gpu_va_allocator.*`; its caller supplies free-range
  and live-allocation arrays so the kernel path need not allocate metadata from
  the heap. It requires exact base/size pairs on free and coalesces adjacent
  extents. The caller must serialize access; it is not yet wired to a
  device-specific aperture or VMID.
- **GFX12 PTE encoder**: a portable GFX12.0-only encoder now validates 4 KiB
  alignment, the 44-bit DMA limit, NC/UC memory types, access permissions, and
  emits the verified GFX12 PTE fields. It does not program page tables, select
  hub-specific policy, or support GC 12.1.
- **Page-table storage**: allocate and pin the page-table backing according to
  the selected Navi 48 hub configuration. Linux's GFX12 GART baseline allocates
  the GART table in VRAM; a system-memory table is not interchangeable without
  proving hub access and coherency.
- **PTE publication**: write entries, issue the required CPU/device memory
  ordering and cache maintenance, then invalidate the affected hub TLB.
- **Retirement**: stop all GPU users, invalidate/unmap the GPU VA, wait for
  invalidation completion, clear PTEs, then unmap DMA and unpin pages. A timeout
  leaves the mapping owned and retryable; it must never free pages still
  reachable by the GPU.

## GFX12 details that must be verified before coding register writes

- Exact Navi 48 GC, GFXHUB, MMHUB and NBIO IP revisions and instance topology
  from IP Discovery.
- Use `IsGfx12_0PteFormatSupported()` to gate the encoder to GC 12.0.0/12.0.1.
  This is a format predicate, not a substitute for complete IP Discovery or
  validation of the associated GFXHUB/MMHUB instances.
- Which hub(s) require GART mappings for the intended consumer (PSP, SDMA, GFX,
  or display); do not assume one page table serves every client.
- GART aperture base/size and page size from the actual Navi 48 register state.
- Hub TLB invalidation request/acknowledgement registers, VMID selection,
  invalidate range semantics, and timeout/recovery behavior.
- Whether direct PCI DMA addresses returned by the current x86_64
  `ram_address()` identity translation are valid for Navi 48 on the target
  platform, including IOMMU/VT-d configuration and DMA mask constraints.
- A supported IOMMU map/unmap contract if direct DMA is not sufficient.

The current driver has no verified Navi 48 hub register programming path for
these operations. Do not synthesize register offsets from an older generation.

## Implementation sequence

1. Portable physical-to-DMA translation and fake translation tests now exist.
   The Haiku adapter pins and retains pages, but still needs a Haiku target
   build, platform DMA-contract review, and explicit rollback/teardown tests.
2. Add checked GPU-VA range allocator tests (alignment, overflow, fragmentation,
   double-free, stale token).
3. GFX12.0 PTE encoding helper, exact IP-version predicate, and portable tests
   now exist; the predicate still needs to be enforced by the device-side
   mapping owner before any PTE can be published.
4. Add a page-table memory object with explicit CPU and GPU/MC addresses.
5. Add a hub-specific TLB invalidation interface with timeout and failure
   retention tests.
6. Integrate a GTT provider only after all preceding pieces are testable.
7. Keep GTT disabled in device initialization until Navi 48 register behavior
   and real hardware tests confirm map, read/write, unmap, and reuse.

## Safety invariants

- A failed DMA map releases all prior pins and reservations.
- A failed PTE write or TLB invalidation retains ownership of all possibly
  reachable pages and page-table memory.
- No PTE is marked valid before its address and attributes are complete.
- Unmap does not release backing pages until GPU quiescence and TLB invalidation
  are confirmed.
- PCI bus mastering is not enabled merely because a GTT provider exists.
- PSP staging buffers and GPU GTT allocations have separate ownership and
  mapping lifecycles.

## Current completion state

| Component | State |
|---|---|
| VRAM reservation and MM_INDEX access | Existing foundation |
| PSP VRAM provider and shadow synchronization | Existing, VRAM-only |
| System-page pinning and DMA mapping | Not implemented |
| GFX12 PTE encoder | GFX12.0-only portable encoder and tests; not wired to page tables or device IP-version gating |
| GPU VA allocator | Portable fixed-storage allocator and unit tests; not wired to Navi 48 aperture/VMID |
| GART page-table allocation/programming | Not implemented |
| Hub TLB invalidation | Not implemented |
| Safe GTT teardown after GPU quiescence | Not implemented |
| Navi 48 hardware validation | Not performed |

The first implementation milestone is the DMA mapping abstraction, not a guessed
PTE writer. This preserves a clean boundary between Haiku page ownership and
Navi 48 GPU address translation.
