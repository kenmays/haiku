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

## Haiku API audit (target repository master, 2026-12-31)

The source audit identified a usable ACPI table interface, but did **not**
identify a supported driver-facing API for reserving an arbitrary existing
physical RAM range after boot.

### ACPI table access

- Public kernel-driver header: `headers/os/drivers/ACPI.h`.
- Module name: `B_ACPI_MODULE_NAME` (`bus_managers/acpi/v1`).
- The `acpi_module_info` table exposes
  `get_table(const char* signature, uint32 instance, void** tableHeader)`.
- The ACPI bus manager implementation in
  `src/add-ons/kernel/bus_managers/acpi/BusManager.cpp` forwards this to
  ACPICA `AcpiGetTable()` and returns `B_OK` on success.
- Therefore, a driver can request a *known, documented* ACPI signature and
  instance through the loaded ACPI module. It should obtain the module with
  Haiku's module-loading contract and release it during teardown.
- The returned pointer is ACPICA's table pointer, not driver-owned storage.
  Do not free it or retain it beyond the ACPI module/table lifetime. Copy
  validated fields into driver-owned storage while the module is held.
- This API does not enumerate arbitrary tables by scanning physical memory.
  It also does not define an AMD TMR table signature or record layout.

No AMD-specific ACPI table signature/record carrying this Navi48 TMR range has
been established by this audit. The implementation must not invent one or
interpret an unrelated ACPI table (including generic reserved-memory
descriptions) as the TMR source. Until a platform-defined table/record is
identified, the PSP scratch-register path remains the only candidate source
for a system-memory address, subject to address-space and firmware-contract
verification.

### Physical memory reservation

- `headers/os/KernelExport.h` exposes driver-facing physical mapping
  facilities; mapping a physical range creates a virtual mapping and does not
  claim ownership of the underlying RAM pages.
- `headers/private/kernel/vm/vm_page.h` declares
  `vm_page_reserve_pages()` and `vm_page_try_reserve_pages()`. These reserve
  a *count* of pages against allocator priority; they do not pin or reserve a
  specified physical page-number interval. They are private kernel interfaces,
  not a supported device-driver API for claiming arbitrary firmware-owned
  physical pages.
- `vm_page_allocate_page_run()` allocates a page run subject to restrictions;
  it does not adopt an already occupied firmware range.
- The audited `headers/private/kernel/vm/vm.h` exposes internal VM mapping
  functions, but no general post-boot API was found to reserve a specified
  physical interval against the page allocator.
- Consequently, a driver-local overlap registry or a page-count reservation
  would not provide the required physical ownership guarantee.

### Decision

Do not implement a fake system-RAM reservation provider in the accelerant or
probe driver. The safe choices are:

1. Confirm the exact TMR pages are already excluded by Haiku's boot-time
   physical memory map and implement a read-only, non-owning lease with
   verification against that map; or
2. Add a reviewed kernel memory-manager API that atomically claims a specified
   physical page interval, validates that it is eligible and not allocated,
   and returns an ownership token that can be released safely.

Until one of those is available, system-memory TMR acquisition must fail
closed. This is a kernel memory-manager integration dependency, not something
that can be solved by adding more bookkeeping to the GPU driver.

### Source files inspected

- `headers/os/drivers/ACPI.h`
- `src/add-ons/kernel/bus_managers/acpi/BusManager.cpp`
- `headers/os/KernelExport.h`
- `headers/private/kernel/vm/vm.h`
- `headers/private/kernel/vm/vm_page.h`

These paths refer to the Haiku repository's `master` branch at the time of
the audit. Re-check the target branch's headers before compiling a future
adapter.


### Follow-up: boot-time memory-map and page-state audit (2026-12-31)

A deeper source trace found an important qualification to the earlier
reservation conclusion: Haiku has an internal page-state operation for
marking a specific physical page range in use, but it is explicitly an
early-startup facility, not a runtime driver reservation API.

#### Existing page-state operation is startup-only

- `headers/private/kernel/vm/vm_page.h` declares
  `vm_mark_page_inuse()` and `vm_mark_page_range_inuse()`.
- `src/system/kernel/vm/vm_page.cpp` implements the range operation through
  `mark_page_range_in_use(startPage, length, wired)`.
- It takes the free/clear-page queue lock and removes free pages from those
  queues, marking them `PAGE_STATE_WIRED` or `PAGE_STATE_UNUSED`.
- Crucially, the implementation asserts `gKernelStartup` when it removes
  free/clear pages and comments that this violates normal page-reservation
  policy and should happen only during early boot. It panics if a page is
  already active, inactive, modified, or cached.
- Therefore, this is not safe for a graphics driver to call after startup.
  The earlier statement that no range-marking function existed was too broad;
  the corrected statement is that no supported *post-boot driver* reservation
  contract was found.

#### Boot-time reserved gaps are excluded from the allocator

- `headers/private/kernel/boot/kernel_args.h` carries
  `physical_memory_range[]` and `physical_allocated_range[]` into the
  kernel.
- The BIOS/IA32 E820 path in
  `src/system/boot/platform/bios_ia32/mmu.cpp` first inserts only E820 type 1
  (available) ranges, then performs a second pass removing every non-type-1
  range, page-rounding the excluded span outward. Thus E820-reserved and
  other non-available regions do not remain in Haiku's usable physical
  memory list.
- In `src/system/kernel/vm/vm_page.cpp`, `vm_page_init()` initializes the
  page table, then marks physical gaps between the sorted usable-memory
  ranges as `PAGE_STATE_UNUSED`. It separately marks bootloader-allocated
  ranges as `PAGE_STATE_WIRED`. These states are not on the free or cached
  queues, so the page allocator does not hand those pages out.
- `vm_page_init_num_pages()` and the gap-marking loop assume the memory ranges
  are ordered; the BIOS path explicitly sorts them before passing them on.

This establishes a viable *boot-reserved-range* strategy on the inspected
BIOS/E820 path: if the exact TMR pages are absent from
`physical_memory_range[]` because firmware reported them as non-available,
Haiku's VM initializes those pages as unused rather than allocatable. A
driver may then use a strictly non-owning, read-only mapping only after it
can verify that the requested page interval is wholly outside every usable
range and within the VM's represented physical-address span. It must never
call `vm_mark_page_range_inuse()` at runtime and must never release those
firmware-owned pages.

This does **not** yet prove that every TMR address is represented by the
page table, nor does it establish the equivalent EFI boot path's memory-map
classification. The EFI platform's `mmu.cpp` inspected here tracks pages
allocated by the bootloader and converts those allocations into kernel
arguments, but that file alone does not establish how all EFI memory
descriptor types are translated into `physical_memory_range[]`. The EFI
path therefore remains an explicit audit item; do not assume BIOS E820
semantics automatically apply to UEFI.

#### Updated implementation gate

1. For BIOS/E820, prove that the full page-rounded TMR interval is outside
   every usable physical-memory range and is within the range represented by
   the kernel VM page table. Reject partial overlap, arithmetic overflow,
   unsupported address width, and intervals that are not covered by a
   documented firmware-reserved record.
2. For EFI, trace `GetMemoryMap` descriptor handling through the exact boot
   path and prove that the relevant reserved descriptor remains unavailable
   to the kernel allocator after `ExitBootServices`.
3. Expose a kernel-supported read-only query/lease for firmware-reserved
   physical intervals if drivers cannot otherwise verify boot-map ownership.
   Do not export the startup-only `vm_mark_page_range_inuse()` as a runtime
   driver service.
4. Keep the system-memory TMR reader disabled until both the firmware source
   and the boot-path ownership proof are complete.

#### Additional source files inspected

- `headers/private/kernel/boot/kernel_args.h`
- `src/system/boot/loader/kernel_args.cpp`
- `src/system/boot/platform/bios_ia32/mmu.cpp`
- `src/system/boot/platform/efi/mmu.cpp`
- `src/system/kernel/vm/vm_page.cpp`
- `src/system/kernel/vm/vm.cpp`



#### EFI x86-64 descriptor handling is now traced

The EFI path is no longer wholly unresolved for the primary x86-64 target:

- `src/system/boot/platform/efi/arch/x86_64/arch_start.cpp` obtains the EFI
  memory map with `GetMemoryMap()`, exits boot services, refreshes the map
  if necessary, and calls `arch_mmu_post_efi_setup()`.
- `src/system/boot/platform/efi/arch/x86_64/arch_mmu.cpp` builds
  `physical_memory_range[]` from only `EfiLoaderCode`,
  `EfiLoaderData`, `EfiBootServicesCode`,
  `EfiBootServicesData`, and `EfiConventionalMemory`.
- Its second pass removes every descriptor outside those usable types from
  the physical-memory list. This includes `EfiACPIMemoryNVS`,
  `EfiReservedMemoryType`, and other non-usable descriptors. The page
  allocator later marks the resulting gaps `PAGE_STATE_UNUSED`.
- `EfiACPIReclaimMemory` is deliberately not added to the initial usable
  list; the source comment says it is memory that could be used later, but
  this boot path does not make it available to the initial allocator.
- LoaderData is added to `physical_allocated_range[]` as well as the usable
  list, preserving bootloader-owned allocations as wired pages.

Thus, for EFI x86-64 as well as BIOS/E820, a range explicitly described by
firmware as reserved/NVS and excluded from the usable list is kept out of the
normal page allocator. This supports a non-owning lease *only after* the
driver can prove the exact TMR range corresponds to such a firmware descriptor
and verify that the entire page-rounded interval remains outside all usable
and bootloader-allocated ranges. The boot map itself is not a driver-facing
query API, and this audit has not implemented such a query/lease yet.

The 32-bit EFI x86 path delegates descriptor processing to
`build_physical_memory_list()` and `build_physical_allocated_list()` in
`src/system/boot/platform/efi/arch/x86/arch_mmu.cpp`; those helpers need
their own exact descriptor-policy review before claiming equivalent coverage.


#### EFI x86 32-bit descriptor policy confirmed

The 32-bit EFI path in `src/system/boot/platform/efi/arch/x86/arch_mmu.cpp`
delegates to `build_physical_memory_list()` and
`build_physical_allocated_list()` in
`src/system/boot/platform/efi/arch/generic/generic_mmu.cpp`. The generic
helper uses the same two-pass policy as x86-64: only LoaderCode, LoaderData,
BootServicesCode, BootServicesData and ConventionalMemory are initially
usable; all other EFI descriptor types are removed from the usable list.
LoaderData ranges are separately retained as bootloader allocations. Thus
the inspected BIOS/E820, EFI x86 and EFI x86-64 boot paths all keep firmware
non-usable descriptors out of the normal physical page allocator.

This remains a boot-map observation, not a driver-facing range-query API.
The driver still needs an authoritative TMR source and a safe way to verify
that exact TMR pages are among the excluded descriptors before it can map
them non-owningly.


### AMDGPU upstream ACPI TMR contract identified

A current upstream Linux source trace corrected the earlier assumption that
the AMD TMR source might be an ACPI table. For the XCC path, Linux obtains
the TMR through an ACPI namespace device and an AMD-defined `_DSM` method.

Inspected upstream Linux files:
- `drivers/gpu/drm/amd/amdgpu/amdgpu_acpi.c`
  (blob `4874ee864b80716ca4ea53c7d72b8f8579597980`)
- `drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c`
  (blob `ab2861df92e5a03349a29ee8f4b8268ea968e373`)

The XCC DSM contract in `amdgpu_acpi.c` is:
- UUID: `8267f5d5-a556-44f2-b8b4-45562e8c5bec`.
- AMD XCC ACPI HIDs are enumerated from `AMD3000` upward, stopping at the
  first missing sequential HID (Linux currently checks up to 24).
- DSM function 0 reports the supported function count; Linux expects 5.
- DSM function 4 returns the XCC mapping integer. Linux extracts the PF
  PCI domain and bus/device/function plus the physical XCC ID and XCP node.
  The PF SBDF is used to associate the ACPI XCC object with the GPU.
- DSM function 5 (`GET_TMR_INFO`) returns an ACPI package with at least two
  integer elements: TMR base and TMR size.

Linux's `amdgpu_acpi_get_tmr_info()` returns those base/size fields for the
GPU selected by PCI domain and SBDF. In `amdgpu_discovery.c`, if VRAM size
is zero and no PSP scratch TMR is available, Linux uses the ACPI base and
size and selects the discovery buffer at the final 64 KiB of that region.
When PSP scratch size is nonzero, Linux uses the scratch-published location;
the `is_tmr_in_sysmem` classification is derived from zero VRAM size, and
the read path uses system-memory remapping in that case.

#### Haiku API feasibility

The target Haiku `headers/os/drivers/ACPI.h` exposes the required building
blocks:
- `get_device(hid, index, ...)` to enumerate matching ACPI HIDs.
- `get_handle()` to obtain an ACPI namespace handle.
- `evaluate_object()` and `evaluate_method()` to invoke namespace methods.
- `acpi_objects`, `acpi_object_type`, and `acpi_data` to describe method
  arguments and return storage.

The implementation in
`src/add-ons/kernel/bus_managers/acpi/BusManager.cpp` forwards these calls
to ACPICA's `AcpiGetDevices()`, `AcpiGetHandle()`, and
`AcpiEvaluateObject()`. Therefore, Haiku does have an ACPI method-evaluation
path; the previous table-only summary was incomplete.

#### Safe Haiku implementation sequence

1. Enumerate `AMD3000` and subsequent XCC HIDs through the ACPI module.
2. Evaluate DSM function 0 and require the expected supported-function
   contract before invoking functions 4 or 5.
3. Evaluate function 4 and match the returned PF domain/SBDF to the exact
   PCI device being probed. Do not associate by HID ordinal or device name.
4. Evaluate function 5 and strictly validate the returned object type,
   package count, integer element types, nonzero base/size, overflow, and
   alignment. Reject malformed or truncated results.
5. Cross-check the ACPI TMR base/size against the PSP scratch result when
   both are published. Do not silently prefer a conflicting source.
6. Before mapping, verify that the entire page-rounded range is firmware
   reserved and excluded from the kernel allocator. The ACPI _DSM response
   identifies the TMR but does not, by itself, prove that Haiku preserved
   the physical pages from allocation.
7. Copy the validated discovery bytes and keep the system-memory TMR path
   disabled until the non-owning reservation/verification contract exists.

The exact _DSM argument construction and ACPICA output-buffer ownership must
be confirmed against Haiku's ACPI module ABI before coding the evaluator.
No TMR _DSM invocation or physical TMR mapping is enabled by this audit.

### Haiku `_DSM` evaluation ABI and safe output-buffer path (2026-12-31)

The exact ACPI ABI has now been traced through the public header, bus-manager
wrapper, and bundled ACPICA copy code. This resolves the earlier uncertainty
about using ACPICA-allocated output memory.

#### Argument construction

```c
acpi_object_type args[4] = {};
args[0].buffer.object_type = ACPI_TYPE_BUFFER;
args[0].buffer.length = 16;
args[0].buffer.buffer = uuidBytes;
args[1].integer.object_type = ACPI_TYPE_INTEGER;
args[1].integer.integer = 0;          /* DSM revision */
args[2].integer.object_type = ACPI_TYPE_INTEGER;
args[2].integer.integer = function;
args[3].package.object_type = ACPI_TYPE_PACKAGE;
args[3].package.count = 0;
args[3].package.objects = NULL;

acpi_objects list = {4, args};
```

For UUID `8267f5d5-a556-44f2-b8b4-45562e8c5bec`, the 16-byte ACPI
buffer representation is the UUID's first 32-bit, 16-bit and 16-bit fields
in little-endian byte order, followed by the final eight bytes in display
order:

`d5 f5 67 82 56 a5 f2 44 b8 b4 45 56 2e 8c 5b ec`.

The implementation must keep `uuidBytes` and the argument array alive
for the full synchronous method call. The package argument is an empty
package, not a null pointer argument.

#### Use `evaluate_method()` with caller-owned bounded storage

`headers/os/drivers/ACPI.h` defines `acpi_data` as an in/out `{ length,
pointer }` pair and exposes `acpi_module_info::evaluate_method()`. In
`src/add-ons/kernel/bus_managers/acpi/BusManager.cpp`, the wrapper
passes that structure directly to `AcpiEvaluateObject()` as an
`ACPI_BUFFER`. ACPICA therefore updates `length` to the actual output size
on success.

This is the appropriate interface for the `_DSM` package response:

- Allocate a fixed, bounded, suitably aligned caller-owned byte buffer.
- Initialize `acpi_data.length` to the buffer capacity and
  `acpi_data.pointer` to that buffer.
- Call `evaluate_method(handle, "_DSM", &args, &result)`.
- On success, require the returned length to be at least one external
  `ACPI_OBJECT` and no greater than the supplied capacity.
- Validate the root package type, package count, every element type, and
  every nested pointer/array span against the actual returned byte interval
  before dereferencing. Copy the integer results into driver-owned scalar
  fields before the buffer goes out of scope.
- Treat `AE_BUFFER_OVERFLOW` / `B_ERROR` as a hard failure. Do not retry with
  an unbounded allocation or trust a firmware-reported package count.

ACPICA `components/utilities/utcopy.c` was inspected. Its
`AcpiUtCopyIpackageToEpackage()` path serializes the root package,
element arrays, and nested package arrays into the caller-provided output
buffer; package `Elements` pointers refer into that same buffer. The
output is not a flat sequence of `acpi_object_type` values: recursive
package pointers must be range-checked before traversal.

#### Do not use the allocated-buffer shortcut

`evaluate_method()` also accepts `ACPI_ALLOCATE_BUFFER`, but ACPICA
allocates that memory through `AcpiOsAllocate()`. Haiku's
`AcpiOsAllocate()` implementation currently uses `malloc()` and
`AcpiOsFree()` uses `free()`. The public ACPI module does not export a
matching free operation for returned method buffers. Although the
allocator implementation is visible inside the ACPI bus-manager source,
a GPU driver must not call an unexported ACPICA/OS-layer function or
assume it may free the result with an unrelated allocator. Use the
caller-owned buffer path instead.

#### XCC enumeration and identity matching

The concrete query sequence is now defined, but not yet implemented:

1. Enumerate `AMD3000`, `AMD3001`, ... until `get_device()` returns
   `B_ENTRY_NOT_FOUND`. Keep a strict upper bound of 24, matching Linux's
   current XCC enumeration.
2. Resolve each returned namespace path to an `acpi_handle` with
   `get_handle(NULL, path, &handle)`.
3. Evaluate `_DSM` function 0 and require an integer result exactly equal to
   `5`, matching Linux's `AMD_XCC_DSM_NUM_FUNCS` check. This interface uses
   that exact count check; do not reinterpret it as a function-support bitmask.
4. Evaluate function 4; decode the PF SBDF/domain mapping and match all
   fields against the actual PCI device. Do not bind by HID ordinal,
   namespace path, or vendor/device ID alone.
5. Only on an exact PF match, evaluate function 5 and require a package with
   at least two integer elements for base and size. Reject wrong types, short
   packages, zero values, 64-bit overflow, misalignment, and values outside the
   address-width limit once the platform physical-address width is established.
6. Decode the physical XCC ID and XCP node for diagnostics. Do not bind by
   HID ordinal or silently treat distinct XCC objects as one XCC; multiple
   objects may map to the same PF GPU.

The `_DSM` evaluator and parser have since been implemented; see the
implementation record below. This is not evidence that a live firmware query
has succeeded or that the probe driver invokes the adapter.

#### PCI domain/SBDF representation on the x86-64 target

The PCI audit confirms a safe domain rule for the current x86-64 Navi 48
target, with an important architecture boundary:

- Public `pci_info` contains `bus`, `device`, and `function`, but no explicit
  domain member.
- `src/add-ons/kernel/bus_managers/pci/pci.cpp` implements
  `PCI::_CreateVirtualBus()`. On `__i386__` and `__x86_64__`, it explicitly
  rejects any nonzero PCI domain with a panic and maps the virtual bus value
  directly to the physical bus number.
- `PCI::_ReadBasicInfo()` stores that virtual bus in `pci_info.bus`.
- The non-x86 implementation uses a virtual-bus map to encode domain and
  bus, so its semantics must not be generalized from the x86-64 path.

Consequently, on the current x86-64 target the PCI domain is constrained to
zero by the PCI bus manager, and `pci_info.bus` is the actual bus number.
The XCC function-4 PF match can compare domain zero plus bus/device/function
against the GPU's `pci_info`. Keep the domain rule architecture-gated; if
this driver is ever ported to a non-x86 architecture or Haiku gains multiple
PCI domains on x86, it must obtain the real domain from a supported device
attribute/API rather than treating `pci_info.bus` as globally unique.

Source files checked for this qualification:
- `headers/os/drivers/PCI.h`
- `src/add-ons/kernel/bus_managers/pci/pci.cpp`
- `src/add-ons/kernel/bus_managers/pci/pci.h`
- `src/add-ons/kernel/bus_managers/pci/pci_device.cpp`
- `src/add-ons/kernel/bus_managers/pci/pci_root.cpp`

#### Linux behavior cross-check (upstream `amdgpu_acpi.c`)

A final comparison against the current upstream implementation confirms
that function 0 is checked as an exact integer count (`5`), not a bitmask.
Linux then calls function 4 for the PF mapping and, when creating the
per-GPU record, calls function 1 (supported XCP modes), function 2 (current
XCP/memory mode), and function 5 (TMR package). Haiku's first implementation
only needs functions 0, 4 and 5 for the TMR identity/range path; functions 1
and 2 can be added later if the driver needs XCP mode policy.

Linux accepts function 5 when the returned object is a package with at least
two elements and reads the first two integer values as base and size. Haiku
will be stricter: require those two elements to be integer objects, reject
zero/overflow/misaligned ranges, and bound any extra elements and package
tree before copying the values. This prevents malformed firmware objects
from being accepted merely because the package count is large enough.

### Implemented Haiku XCC DSM parser and evaluator adapter (2026-12-31)

The portable parser and Haiku ACPI adapter are now implemented in:

- `kernel/xcc_dsm.h` / `kernel/xcc_dsm.cpp`
- `kernel/haiku_xcc_dsm.h` / `kernel/haiku_xcc_dsm.cpp`
- `tests/xcc_dsm_test.cpp`

The portable parser accepts only bounded caller-buffer external objects. It
checks object-array spans and alignment, recursively validates package
children and string/buffer payloads, caps recursion at eight levels, caps
package elements at 64 and total objects at 256, and copies scalar results
out before the ACPI output buffer is reused. The TMR parser requires at
least two integer package elements and rejects zero, overflowing, or
non-page-aligned base/size values. The adapter currently applies a 64-bit
range check; it does not yet know the active platform physical-address
width, which remains a separate validation input. The PF mapping decoder extracts domain,
bus, device, function, physical XCC ID, and XCP node.

The Haiku adapter constructs the four `_DSM` arguments, uses the verified
UUID byte order, evaluates into a 4 KiB aligned caller-owned buffer, and
checks the returned length before parsing. It enumerates up to 24 sequential
`AMD3000` HIDs, requires function 0 to return exactly five, matches function
4 against the complete caller-supplied PCI domain/BDF, and evaluates
function 5 only for matching objects. If multiple XCC objects map to the
same PF, their TMR base/size values must agree.

Build integration now includes both adapter source files in the RDNA4
kernel add-on Jamfile. The portable test workflow builds/runs the parser
tests and syntax-checks the Haiku adapter against the public ACPI headers.

**Probe integration is now present:** the probe driver loads the ACPI module
optionally and calls `QueryXccTmr()` for each supported PCI function using its
x86-64 domain-zero BDF. A successful result is retained in the probe-device
state and logged; ACPI absence or an unsupported XCC namespace does not block
ordinary PCI probing. This is metadata discovery only. No firmware has been
queried on physical Navi48 hardware. The returned TMR still must pass a
kernel-supported reserved-memory verification/lease before any system-memory
mapping or IP Discovery read is permitted. This integration does not enable
system-memory TMR acquisition, GPU initialization, or display modesetting.

### Follow-up: kernel-argument ABI and EFI metadata handoff audit (2026-12-31)

The next source pass examined the boot-to-kernel handoff layout before changing it. Adding a reserved-range array directly to the current structure is not a local bootloader edit.

#### Current handoff contract

- `headers/private/kernel/boot/kernel_args.h` defines `CURRENT_KERNEL_ARGS_VERSION` as 1. The packed `kernel_args` structure carries `kernel_args_size` and `version` at its start.
- The structure transports usable physical ranges and bootloader-allocated physical ranges, but no typed list of firmware descriptors removed from the usable list.
- `kernel_args_size_v1` is defined as the current structure size minus the final microcode pointer and size fields. This compatibility convention is not permission to append fields without checking all size/version consumers.
- EFI range lists are normalized and sorted before handoff. The EFI generic helper adds only LoaderCode, LoaderData, BootServicesCode, BootServicesData, and ConventionalMemory, then removes every other EFI descriptor that overlaps the candidate usable list.
- EFI LoaderData is separately represented as allocated physical memory by the x86-64 path and the generic EFI helper.

#### Why a typed reserved list is still needed

The usable-range complement is not a sufficient TMR proof. It also includes MMIO, address holes, runtime-service regions, unusable memory, and other non-usable EFI types. The driver must distinguish explicitly reserved RAM (such as ACPI NVS or applicable firmware-reserved descriptors) from non-RAM address space and reclaimable memory. A successful `_DSM` response supplies a candidate address and size, but does not encode the EFI/E820 memory type backing those pages.

A future handoff needs typed provenance, not just a second untyped `addr_range[]`. At minimum it must retain a normalized type identifier and a completeness/overflow state. Only documented reserved-RAM types should be eligible for a non-owning TMR lease. MMIO, ACPI reclaim, runtime code/data, unusable memory, and unknown types must not be promoted to eligible RAM merely because they are absent from `physical_memory_range[]`.

#### Required compatibility and capacity work before coding

1. Trace every writer and reader of `kernel_args_size`, `kernel_args_size_v1`, and `version` across loader, boot platforms, kernel startup, and architecture code. Establish the deployed ABI compatibility contract before incrementing the version.
2. Inspect definitions and insertion semantics of `MAX_PHYSICAL_MEMORY_RANGE`, `MAX_PHYSICAL_ALLOCATED_RANGE`, and the `insert_physical_*_range()` helpers. The reserved descriptor list needs an explicit capacity policy; silent truncation is unsafe.
3. Preserve descriptor type and full 64-bit physical base/length before clipping to the architecture's supported physical map. Reject overflow in EFI PhysicalStart plus NumberOfPages times page size, and in E820 base plus length.
4. Normalize only eligible reserved-RAM types, sort them, and reject or explicitly merge overlaps only when source types and provenance permit it. Mark metadata incomplete if capacity is exceeded or a descriptor is malformed; an incomplete list must make the TMR lease fail.
5. Validate at kernel startup that every reserved record is page-aligned, nonzero, non-overflowing, and non-overlapping with usable or bootloader-allocated ranges, and is within the physical address span represented by the VM. Drivers must not infer the maximum physical address from the `_DSM` payload.
6. Add a kernel-exported read-only lease/query interface only after metadata is retained and validated. It must verify full containment in an eligible reserved-RAM record, reject duplicate/conflicting claims, return an opaque token, and support safe release. A non-owning release drops only the driver's claim; it never returns firmware-owned pages to the allocator.

#### EFI and BIOS source classification

- EFI x86-64: `arch_mmu_post_efi_setup()` has direct access to each EFI descriptor; preserve typed provenance there before the memory map is discarded.
- EFI x86: the architecture path delegates to `build_physical_memory_list()` and `build_physical_allocated_list()` in `arch/generic/generic_mmu.cpp`. A typed collector should share policy there rather than duplicate it in the x86 wrapper.
- BIOS E820: the `extended_memory` record retains base, length, and type. Only type 1 enters the usable list; all other types are removed. Preserve original E820 types and do not classify unknown types as eligible reserved RAM. E820 type 2 and type 4 are candidates for explicit reserved-RAM policy; type 3 (ACPI reclaim) remains ineligible absent a separate documented lifetime contract.

#### Current decision

No kernel-argument layout or allocator behavior has been changed in this step. The version/size readers and range-capacity semantics must be fully traced first. The safe implementation boundary is typed firmware descriptor provenance in boot arguments, kernel validation, then an opaque non-owning lease. Until all three exist, the system-memory TMR reader remains disabled and no TMR physical mapping or IP Discovery read may occur.

### Follow-up: range capacity and EFI collector semantics (2026-12-31)

A direct source inspection of the current branch confirmed the following details.

#### Kernel-argument structure and versioning

- `kernel_args` is packed and starts with `kernel_args_size` and `version`. The current version is 1.
- `kernel_args_size_v1` is currently `sizeof(kernel_args)` minus the final microcode pointer and microcode-size fields. It is not a separately versioned extension area.
- The common structure includes `num_physical_memory_ranges` and `physical_memory_range[MAX_PHYSICAL_MEMORY_RANGE]`, plus the analogous allocated-range list. It has no reserved descriptor list.
- The size/version contract must be preserved explicitly when adding fields. The next code change should not assume that changing the C structure automatically makes older bootloader/kernel combinations safe.

#### Range insertion semantics and risks

- `insert_physical_memory_range()` and `insert_physical_allocated_range()` delegate to `insert_address_range()` in `src/system/boot/loader/kernel_args.cpp`.
- The helper page-rounds the start down and the supplied size up, merges touching/overlapping ranges, and returns `B_ENTRY_NOT_FOUND` if it needs a new slot and the fixed array is full.
- The generic insert helper computes `end = start + size` without first checking unsigned overflow. It also rounds the size independently of the start offset. New reserved-descriptor collection must not reuse this helper blindly: preserve exact descriptor bounds first, validate arithmetic, then apply an explicitly specified outward page normalization.
- The fixed capacities are not declared in `kernel_args.h`; they arrive through platform/architecture kernel-argument headers. The exact definitions and all consumer-side validation remain to be traced before a layout patch.

#### EFI collector behavior

- EFI x86-64 scans the firmware map directly in `arch_mmu_post_efi_setup()`. Its first pass adds LoaderCode, LoaderData, BootServicesCode, BootServicesData, and ConventionalMemory to the usable list. Its second pass removes every other EFI type from that list.
- EFI x86 uses `build_physical_memory_list()` in `arch/generic/generic_mmu.cpp` for the same two-pass policy. Its separate `build_physical_allocated_list()` records LoaderData.
- Both paths calculate descriptor end as `PhysicalStart + NumberOfPages * 4096` (or `B_PAGE_SIZE`) without a local checked-multiply/checked-add step. The x86-64 path also uses the end to derive the original descriptor size. A typed collector must reject malformed/overflowing descriptors before any normalization or subtraction.
- The EFI generic helper currently ignores the return value of `insert_physical_memory_range()` in its usable-list pass; this is existing behavior and reinforces that a new reserved-list collector must explicitly mark metadata incomplete on capacity failure.
- The x86-64 path asserts successful insertion of LoaderData allocations, while the generic helper does likewise for its LoaderData pass.

#### Consequence for the reserved-memory implementation

Do not store reserved records in a coalescing `addr_range` array unless their source type is retained separately and merge rules are proven. Distinct EFI types may be adjacent or overlapping in malformed maps; coalescing them without provenance would erase the very evidence the TMR lease needs. Prefer fixed-size typed records (base, length, normalized source type) with a sticky completeness flag. Reject overflow, invalid descriptor sizes, and capacity exhaustion. Kernel validation should treat an incomplete list as unusable for TMR leases.

No boot ABI or memory allocator code was changed in this pass. The existing driver remains unable to map the TMR region; this audit is preparation for the coordinated ABI change.


### Follow-up: Haiku `listarea` command audit (2026-12-31)

The branch's `src/bin/listarea.c` command was inspected together with
`headers/os/kernel/OS.h`, `src/system/libroot/os/area.c`, and the kernel
area-info implementation in `src/system/kernel/vm/vm.cpp`.

#### What the command actually reports

- With no arguments, `listarea` enumerates teams using
  `get_next_team_info()`, then enumerates each team's areas using
  `get_next_area_info()`.
- An argument parsed by `atoi()` as a positive number is treated as a team
  ID. Other arguments are matched as substrings of `team_info.args`.
- Team ID 1 is specially labelled "KERNEL SPACE"; the command then asks
  `get_next_area_info(1, ...)` for that team's areas.
- Each row prints the area ID/name, virtual base address, virtual size,
  RAM-size estimate, copy count, page-in/page-out counters, wiring/lock mode,
  and protection flags.
- The command prints system-wide page totals from `get_system_info()`, but
  hard-codes a 4 KiB page-size conversion and stores the converted totals in
  `int32`. This is not a robust architecture-neutral accounting path on
  systems with a different page size or sufficiently large page counts.

#### Kernel semantics and limitations

The kernel's `fill_area_info()` implementation populates:

- `address` and `size` from the area's virtual base and virtual size.
- `lock` from the area's wiring mode and `protection` from its VM
  protection flags.
- `ram_size` as `cache->page_count * B_PAGE_SIZE`. The source explicitly
  notes this is a simplification: the cache may be larger than the area.
  Therefore this value is not an exact per-area resident-page count and
  should not be summed as if every area owned disjoint physical pages.
- `copy_count` from the cache's copied-page count.
- `in_count` and `out_count` as zero; the source has a TODO to retrieve
  real values.

The `get_next_area_info()` cookie is a virtual-address traversal cursor:
the kernel finds the next area at or after that virtual base and updates the
cookie to `area->Base() + 1`. It is not a physical-page cursor or a firmware
memory-map iterator. The user syscall wrapper validates the user pointers and
checks access to other teams; non-root callers have protection flags masked.

#### Consequence for RDNA4 TMR validation

`listarea` can help an operator confirm that a named kernel mapping/area
exists, inspect its virtual address and size, and observe its wiring/protection
attributes. It cannot reveal the underlying physical base, EFI/E820 descriptor
type, whether the pages overlap allocator-managed RAM, or whether a driver
holds a valid exclusive/non-owning reservation lease. A wired area only
describes VM wiring; it does not independently prove firmware ownership or
reserved-memory provenance.

Do not use `listarea` output, `ram_size`, or the presence/absence of an area
as authorization to map or read the system-memory TMR. The implementation
gate remains typed boot-memory provenance plus kernel-side validation and an
opaque lease. A future diagnostic command/API should expose an explicit
kernel-validated reservation record (source type, physical base/length,
validation state, and lease state) rather than infer it from ordinary area
statistics.


### Follow-up: boot-argument ABI consumer audit (2026-12-31)

The loader handoff and kernel entry point were inspected directly in
`src/system/boot/loader/main.cpp` and `src/system/kernel/main.cpp`.

#### Confirmed handoff contract

- The loader sets `gKernelArgs.version` to
  `CURRENT_KERNEL_ARGS_VERSION` and initially sets
  `kernel_args_size` to `sizeof(kernel_args)`.
- If no microcode payload is present, the loader reduces the advertised
  size to `kernel_args_size_v1`. If microcode is present, it advertises
  the full current structure size.
- The kernel entry point `_start()` accepts only version
  `CURRENT_KERNEL_ARGS_VERSION`. For version 1 it accepts either the
  legacy `kernel_args_size_v1` size or exactly `sizeof(kernel_args)`.
  Other sizes or versions cause an early boot failure.
- The kernel copies exactly the advertised number of bytes into its
  static `sKernelArgs` object after the size/version check. The legacy
  v1 path explicitly initializes the trailing microcode pointer and size
  to null/zero before that copy.
- This is a strict paired-loader/kernel ABI, not a general forward-compatible
  extension mechanism. Appending a typed reservation array while retaining
  version 1 would change `sizeof(kernel_args)`; old kernels reject the
  new full size, and new kernels have no generic optional-tail parser.
  A version bump also requires the loader and kernel to be updated as a
  coordinated pair.

#### Architecture/platform layout finding

- `kernel_args.h` includes `<platform_kernel_args.h>` and
  `<arch_kernel_args.h>` before defining `kernel_args`. The x86
  architecture structure is in
  `headers/private/kernel/arch/x86/arch_kernel_args.h`; the x86-64
  build uses the x86 architecture header rather than a separate
  `arch/x86_64/arch_kernel_args.h` file.
- The physical-memory and physical-allocated array capacities are
  referenced in the common structure but are not defined in that file.
  The exact platform header definitions and all non-x86 platform
  variants still need a repository-wide path/include audit. No capacity
  value is inferred or hard-coded here.

#### Design decision

Do not add the typed reserved descriptor array to the existing v1 layout
as an unversioned tail, and do not overload the microcode tail or the
existing untyped range arrays. The safe design choices to evaluate next are:

1. A coordinated v2 `kernel_args` ABI with explicit size/version validation
   and bootloader/kernel updates in the same change set; or
2. A separately versioned, fixed-width extension record referenced through
   a v2 handoff field, with its own size, version, count, flags, and
   bounds-checked physical/virtual storage contract.

The v2 path must preserve the existing v1 acceptance behavior for
bootloader/kernel pairings that are intentionally supported. It must also
make metadata completeness explicit: malformed descriptors, arithmetic
overflow, unsupported source types, and capacity exhaustion must make
TMR reservation validation fail closed.

No code or ABI changes were made in this audit. Before implementation,
the remaining audit is to identify the platform header definitions and
trace every boot entry/architecture path that constructs or consumes the
handoff, then select the smallest compatible v2 shape.


### Follow-up: platform header and range-capacity audit (2026-12-31)

The complete repository tree for the audited branch was searched for
`platform_kernel_args.h` and `arch_kernel_args.h`. The range capacities
are platform-specific compile-time constants, not architecture-wide
constants.

#### Platform capacities

| Platform header | Physical memory ranges | Physical allocated ranges | Virtual allocated ranges | SMP CPUs |
|---|---:|---:|---:|---:|
| `bios_ia32` | 32 | 32 | 32 | 64 |
| `efi` | 32 | 32 | 32 | 64 |
| `pxe_ia32` | inherits BIOS | inherits BIOS | inherits BIOS | inherits BIOS |
| `openfirmware` | 32 | 32 | 32 | 1 |
| `amiga_m68k` | 4 | 8 | 32 | 1 |
| `atari_m68k` | 4 | 8 | 32 | 1 |
| `routerboard_mipsel` | 4 | 8 | 32 | 1 |
| `u-boot` | 4 | 8 | 32 | 1 |

The loader test fixture at
`src/tests/system/boot/loader/platform_kernel_args.h` uses capacities
4/4/4 and four CPUs; it is a test configuration, not a production platform.

The EFI platform header explicitly says it currently reuses the BIOS IA-32
platform-argument shape. PXE directly includes the BIOS platform header.
These shared definitions should remain shared rather than be duplicated
in an RDNA4-specific header.

#### Architecture scope

The tree contains architecture argument headers for ARM, ARM64, M68K,
MIPSel, PPC, RISC-V 64, SPARC, and x86. The common physical-memory range
arrays are in `boot/kernel_args.h`; their capacities are supplied by the
selected platform header. The x86 architecture header defines the x86
architecture-specific payload and is the relevant architecture payload for
the x86/x86-64 boot paths. The other architecture headers have different
architecture-specific payloads and must not be assumed to share the x86
layout.

#### Implications for a typed reservation extension

- A fixed array sized to 32 records would exceed the existing physical-range
  capacities on several embedded/legacy platforms (4 records), while the
  x86 EFI/BIOS configuration has 32. Do not derive the new descriptor
  capacity from a single platform's existing array.
- The typed list needs its own explicit capacity and completeness flag.
  If it fills, set completeness false and make TMR leasing unavailable;
  never silently drop a descriptor.
- Since the RDNA4 driver targets x86-64, the initial implementation can
  scope collection to EFI x86-64 and BIOS/PXE x86 only if the source
  policy is explicit. Other platforms should compile with an empty,
  unsupported extension and no TMR lease, rather than inherit guessed
  semantics.
- The platform header is selected by the build's platform include path.
  The new extension's ABI definitions should live in a common boot header
  and avoid adding AMD-specific types to generic kernel arguments.

No source or ABI changes were made in this audit. The next source pass
must inspect the actual platform selection/build include paths and
boot-entry paths for x86 BIOS, PXE, EFI IA-32, and EFI x86-64, then
design the x86-only v2 handoff so non-x86 builds remain unaffected.


### Follow-up: x86 boot-platform build-path audit (2026-12-31)

The boot Jamfiles were inspected to establish which platform and
architecture headers are selected for the relevant x86 paths.

- The common loader is built with `UsePrivateKernelHeaders` and selects
  `_BOOT_PLATFORM_EFI` for EFI, or `_BOOT_PLATFORM_BIOS` for non-EFI
  x86 boot. Its x86 loader configuration also defines the alternate
  x86-64 boot architecture.
- The EFI platform Jamfile adds the EFI platform header directory and
  selects `arch/$(TARGET_ARCH)`. For x86-64, its architecture Jamfile
  compiles the x86-64-specific `arch_mmu.cpp` plus the generic EFI MMU
  collector. This is the direct path relevant to Navi48 systems booted
  through UEFI.
- EFI IA-32 selects the separate x86 architecture implementation and
  also compiles the generic EFI MMU collector.
- BIOS IA-32 uses the BIOS platform header and BIOS platform MMU
  implementation. PXE IA-32 reuses the BIOS platform source set and
  includes the PXE platform header, which itself includes the BIOS
  platform kernel-argument header.
- The EFI platform header and BIOS IA-32 platform header currently
  define the same 32/32/32 range capacities and the same x86 platform
  argument payload. The PXE header inherits those definitions.

#### Implementation boundary

For the RDNA4 TMR path, the first implementation should target the
EFI x86-64 collector in
`src/system/boot/platform/efi/arch/x86_64/arch_mmu.cpp`. The EFI IA-32
and BIOS/PXE collectors should be handled as explicit follow-up
implementations, not assumed to inherit correct typed provenance merely
because they share the legacy range capacities. Non-x86 EFI builds must
continue to compile without advertising TMR reservation support.

The extension design should avoid changing the existing platform
argument payload: the common versioned extension can be referenced from
a new, explicitly versioned handoff field, while the platform collector
populates typed records. This remains a design direction, not an
implemented ABI. No boot code or structure layout has been changed.
