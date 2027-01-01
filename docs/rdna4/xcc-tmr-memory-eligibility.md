# XCC TMR physical-memory eligibility and lease design

## Status

The EFI x86-64 boot handoff preserves the original EFI descriptor type,
physical start, page count (as a byte size), and attributes. The kernel
validates the handoff structure. **No descriptor is currently authorized for
an XCC TMR lease**, and the graphics driver must not map or read the TMR.

This is intentional. EFI descriptor provenance is necessary, but a descriptor
type by itself is not proof that an address range is ordinary physical RAM.

## EFI descriptor policy

The collector preserves all descriptors without merging them. The following
classification is deliberately conservative:

| EFI memory type | TMR eligibility from this descriptor alone | Reason |
| --- | --- | --- |
| Reserved (0) | No | May describe reserved RAM, firmware-owned memory, or a non-RAM reservation. |
| Loader code/data (1/2) | No | Boot-loader lifetime and ownership are not a stable TMR contract. |
| Boot-services code/data (3/4) | No | Reclaimed after ExitBootServices and made available to the OS. |
| Runtime-services code/data (5/6) | No | Firmware runtime ownership must be preserved. |
| Conventional (7) | No | Ordinary allocatable RAM, not a firmware TMR reservation. |
| Unusable (8) | No | Explicitly unusable memory. |
| ACPI reclaim (9) | No | Reclaimable after ACPI table processing; not a permanent reservation. |
| ACPI NVS (10) | No | Firmware-preserved memory, but not independently proven to be RAM suitable for TMR. |
| MMIO / MMIO port space (11/12) | No | Device address space, not system RAM. |
| PAL code (13) | No | Firmware/platform-owned memory. |
| Persistent memory (14) | No | Different memory semantics; not accepted as TMR DRAM. |
| Unaccepted memory (15) | No | Not yet accepted/initialized for ordinary use. |
| Unknown / future values | No | Fail closed. |

In particular, EfiReservedMemoryType is only a candidate for further
corroboration. It must not be treated as proof of RAM.

## Evidence required before eligibility

A future policy may authorize a range only when all of these independent
conditions are satisfied:

1. The AMD XCC DSM result identifies the TMR base and size for the exact PCI
   function being initialized.
2. The entire TMR interval is contained in one firmware reservation with
   stable lifetime. Partial overlap or spanning multiple descriptors fails.
3. An independent platform memory-resource description confirms that the
   complete interval is system DRAM, not a hole, MMIO aperture, PCI BAR, or
   other device range. The EFI descriptor itself is not independent evidence.
4. The interval is page aligned, non-empty, non-overflowing, within the
   platform physical-address width, and does not overlap kernel, loader,
   framebuffer, ACPI, runtime-service, or other claimed ranges.
5. The provenance is complete. A truncated descriptor list, unknown ABI
   version, unknown flags, or unsupported boot path fails closed.

Potential corroborating sources must be evaluated carefully. ACPI SRAT describes
NUMA proximity and is not by itself a complete RAM resource map. ACPI NFIT
describes NVDIMM regions and is not a substitute for DRAM proof. A suitable
ACPI memory-device/resource description or an explicitly documented platform
firmware contract would need to establish the physical resource class and
extent.

## VM integration findings

The existing VM page API is not a runtime TMR lease API:

- vm_mark_page_range_inuse() delegates to mark_page_range_in_use().
- That helper removes pages from the free/clear queues and marks them wired or
  unused, but asserts gKernelStartup when it removes a free page. It is an
  early-boot operation, not a safe post-startup reservation primitive.
- vm_lookup_page() only returns metadata for pages represented in the VM's
  sPages array. Physical addresses outside the managed physical-memory
  ranges have no vm_page entry.
- vm_page_free_etc() returns a page to the allocator. It must never be used
  to release firmware-owned TMR memory.
- vm_map_physical_memory() maps a physical interval but does not itself
  establish that the interval is RAM, reserved, exclusive, or safe to access.

Therefore the TMR lease must not be implemented by simply calling
vm_mark_page_range_inuse() from the graphics driver or by treating a
successful physical mapping as proof of ownership.

## Required lease semantics

The eventual kernel API should be kernel-only and non-owning. It must:

- Require a validated, complete provenance record and the independent RAM
  corroboration described above.
- Verify full containment and physical-address-width limits with checked
  arithmetic.
- Atomically reject duplicate or overlapping active leases.
- Prevent the VM allocator from allocating any represented pages in the
  interval, without assuming the early-boot-only helper is callable later.
- Keep firmware ownership separate from VM page ownership.
- Permit unmapping/revoking the driver's mapping without returning firmware
  pages to the general allocator.
- Define a stable lifetime across device detach, driver reload, and system
  shutdown. A driver close must not release the firmware reservation itself.

Until those semantics and tests exist, XCC TMR mapping and reads remain
disabled.

## Required tests

Before enabling the API, add tests for descriptor-type rejection, missing or
incomplete provenance, independent-RAM proof failures, partial containment,
range overflow, physical-address-width violations, unaligned ranges, overlap
with existing reservations, duplicate leases, concurrent claims, driver
detach/reload, and the invariant that lease release never frees firmware pages.
