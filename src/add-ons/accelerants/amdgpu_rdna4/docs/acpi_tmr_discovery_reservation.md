# ACPI TMR discovery and system-memory reservation

## Status

This document defines the next safe implementation gate for IP Discovery TMR
when the PSP publishes a TMR in system memory. It is an implementation plan,
not a claim that ACPI table discovery or physical-memory reservation is
implemented.

The current branch has:
- A platform-neutral `DiscoveryTmrInputs` structure and
  `ResolveDiscoveryTmr()` resolver.
- A read-only Haiku physical-memory mapping adapter for a supplied physical
  range.
- A `HaikuDiscoveryTmrReader` that delegates reservations to an injected
  `HaikuTmrReservationOps`.
- A VRAM-only range registry/provider.

The current system-memory adapter does **not** discover ACPI tables and does
**not** reserve system RAM: `HaikuSystemMemoryTmrReader::ReserveTmr()` and
`ReleaseTmr()` return false. The current VRAM registry rejects
`inSystemMemory` ranges. The probe driver does not instantiate the device
lifecycle.

## Required separation of responsibilities

1. **Firmware table discovery**
   - Obtain the ACPI table through Haiku's supported ACPI subsystem interface,
     not by scanning arbitrary physical memory.
   - Validate the ACPI table signature, declared length, checksum, revision,
     and every field used to derive a TMR range.
   - Treat the table as untrusted firmware input. Reject zero-length,
     overflowing, misaligned, implausibly large, or out-of-policy ranges.
   - Record the exact table identity and the provenance of the range.
   - Do not interpret a generic ACPI reserved-memory range as an AMD TMR
     without the AMD-defined table/record and matching platform semantics.

2. **Cross-check with PSP-published location**
   - Read the documented driver scratch registers only after the relevant
     discovery registers are safely available.
   - Distinguish VRAM offsets from system physical addresses; never infer the
     address space solely from a nonzero scratch size.
   - If ACPI and PSP describe the same TMR, require exact agreement on the
     physical base and usable extent (after applying the documented layout).
   - If they disagree, fail closed and log both sources. Do not choose the
     larger range or silently fall back to an unrelated range.
   - A VF path needs its own documented source and must not reuse bare-metal
     assumptions.

3. **Physical-memory ownership**
   - A read-only `map_physical_memory()` mapping is not a reservation. It
     prevents neither the page allocator nor another subsystem from using the
     same pages.
   - Determine whether Haiku's boot-time physical memory map already marks
     the range reserved (for example, firmware-reserved/ACPI NVS semantics).
     If it is already reserved, verify that status and retain a non-owning
     lease; do not attempt a second reservation.
   - If it is not reserved, use a supported kernel physical-memory reservation
     API or add a reviewed memory-manager integration. Do not simulate
     reservation with a private interval list.
   - The reservation owner must be device-scoped, reject overlaps with RAM
     allocations and other device reservations, and preserve the reservation
     until all mappings and readers are gone.
   - If the platform has no supported reservation mechanism, keep system-RAM
     scratch TMR unsupported and leave the device probe-only.

4. **Mapping and lifetime**
   - Validate the full physical range and page-rounded mapping span before
     mapping.
   - Keep the mapping cookie even on partial mapping failures so cleanup can
     be retried.
   - Copy the discovery bytes into driver-owned memory, unmap the physical
     range, and retain only the physical reservation lease for as long as the
     hardware/firmware contract requires it.
   - Teardown order: stop readers; unmap; release only reservations owned by
     this driver; then release PCI/BAR resources. A failed cleanup must retain
     the owner object and retry state rather than silently discard it.

## Required tests

- ACPI table checksum, truncated header, undersized/oversized length, bad
  signature, invalid revision, integer overflow, unaligned range, and
  duplicate/conflicting records.
- PSP scratch address-space decoding and exact ACPI/PSP agreement.
- Reject mismatched ACPI and scratch ranges, overlap with ordinary RAM,
  overlap with another GPU, and ranges outside the physical-address width.
- Verify that mapping alone never marks a range reserved.
- Verify reservation failure prevents mapping and parsing.
- Inject map, unmap, reserve, and release failures; verify retry state and
  teardown ordering.
- Verify that a system-memory TMR is never passed to the VRAM allocator or
  MM_INDEX access path.

## Implementation gate

Before adding a concrete provider, inspect the exact ACPI module/API and
physical-memory reservation interfaces in the target Haiku revision. The
provider must be implemented against those actual contracts and tested in a
Haiku kernel build. Do not invent an ACPI function name or assume that
`map_physical_memory()` reserves the mapped pages.

Until that work is complete, the supported state is:
- VRAM TMR: only when the signature and VRAM reservation provider succeed.
- System-memory ACPI TMR: discovery input/resolution and read-only mapping
  scaffolding only; reservation is unsupported.
- Probe driver: probe-only; no PSP boot, DCN401 initialization, or scanout.
