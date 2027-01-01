RDNA4 PCI device lease audit
=============================

Review baseline
---------------

Branch: `rdna4/dcn401-hdmi-frl-foundation`
Reviewed code commits:
`e58e1bc4327e3ac8e78c13b35a2ebef142a3a171` (explicit lease teardown)
`bca36b70e3b78870eab250cce62a945769da4bbe` (uncached BAR mapping)
`01af8c4c156bdf4c43fd6ac1c78ac5691f847eff` and
`bafe00bf6e242c62eebae2375a3f9c2e0b7b7845` (PCI unreserve error/retry handling)

This audit examines the Haiku PCI bus manager and the RDNA4 BAR5 lease
adapter. It is a source-level review; it does not claim a Haiku kernel build
or hardware validation.

Sources inspected
-----------------

* `headers/os/drivers/PCI.h`
* `src/add-ons/kernel/bus_managers/pci/pci.cpp`
* `src/add-ons/kernel/bus_managers/pci/pci_module.cpp`
* `src/system/kernel/device_manager/device_manager.cpp`
* `src/add-ons/accelerants/amdgpu_rdna4/kernel/haiku_pci_device.h`
* `src/add-ons/accelerants/amdgpu_rdna4/kernel/haiku_pci_device.cpp`
* `src/add-ons/accelerants/amdgpu_rdna4/kernel/haiku_mmio_platform.cpp`
* `src/add-ons/accelerants/amdgpu_rdna4/kernel/pci_resources.cpp`
* `src/add-ons/kernel/drivers/graphics/amdgpu_rdna4/driver.cpp`

Haiku PCI reservation semantics
-------------------------------

The public PCI module exposes `reserve_device()` and
`unreserve_device()`. The implementation in `pci.cpp` resolves the
virtual bus to PCI domain and bus, locates the PCI device node, and creates
a `legacy_driver` child node carrying the driver name and cookie. This is
the kernel's ownership arbitration mechanism for legacy drivers; it is not
equivalent to enabling PCI decoding, mapping a BAR, or enabling bus mastering.

The unreserve path locates the driver node by the same name/cookie attributes
and unregisters the driver and legacy nodes. The original implementation
discarded both `unregister_node()` results and returned `B_OK` even if a node
remained. This branch now propagates unregister errors. It also handles a
partial prior unreserve: if the driver child was successfully removed but
removing its legacy parent failed, a retry accepts `B_ENTRY_NOT_FOUND` for
the child and continues removing the parent. This matters because the lease
retains `fReserved` after an unreserve error and retries with the same cookie.
The change is in `src/add-ons/kernel/bus_managers/pci/pci.cpp`.

The RDNA4 lease passes its own object address as the reservation cookie and
uses the same stable driver name for reserve/unreserve. This pairing is
correct for the existing API. The lease object must remain at a stable
address for the complete reservation lifetime.

Current RDNA4 lease behavior
----------------------------

`HaikuDcn401DeviceLease::Acquire()` currently:

1. Requires the PCI reservation/config access methods and BAR index 5.
2. Reserves the PCI function with the driver name and lease object cookie.
3. Saves the PCI command register.
4. Enables memory decoding only if it was previously disabled.
5. Verifies the memory-decode bit after the write.
6. Maps the validated BAR5 range as a kernel area.
7. Does not enable PCI bus mastering.

`Release()` unmaps the area first, restores only the memory-decode bit
changed by this driver (preserving other command bits), verifies that bit,
and then calls `unreserve_device()`. State is retained when an operation
reports failure so the caller can retry.

A small hardening change was committed: `Acquire()` now rejects any
`HasPendingCleanup()` state rather than checking only the reservation and
mapping fields. This prevents a new acquisition from overwriting a lease
object that still records unfinished cleanup.

Lease and device destruction contract
--------------------------------------

The lease destructor no longer discards a failed `Release()`: it fail-stops
if pending cleanup remains. The `HaikuRdna4Device` composition-root
destructor similarly checks `Shutdown()` and `HasPendingCleanup()`, and
fail-stops if ownership remains. Callers must explicitly complete teardown
and retain the object after any failed cleanup so they can retry.

The current probe driver still does not instantiate this lease. The next
integration must use persistent per-function state, not a temporary open
cookie, and must keep that state alive until `Shutdown()` confirms that all
resources are released.

Mapping policy still needs validation
-------------------------------------

`MapDcn401RegisterBar()` now passes
`B_ANY_KERNEL_BLOCK_ADDRESS | B_UNCACHED_MEMORY` to
`map_physical_memory()`, with kernel read/write area permissions. The
mapping helper validates BAR5, nonzero base, page alignment, size, and
end-address overflow. The Haiku VM implementation in
`src/system/kernel/vm/vm.cpp` extracts the memory type from `addressSpec`
and passes it to `arch_vm_set_memory_type()`. On x86,
`src/system/kernel/arch/x86/arch_vm.cpp` applies the requested memory type
through the architecture VM memory-type path. Explicitly selecting
`B_UNCACHED_MEMORY` avoids relying on the weaker default path, which allows
an existing overlapping range to determine the effective type. This is a
source-level confirmation of the requested uncached policy, not runtime
validation of Navi48 register access or every PAT/MTRR interaction.

Probe-driver integration status
-------------------------------

The current `driver.cpp` intentionally does not reserve the GPU, map BAR5,
enable bus mastering, or program hardware. It enumerates PCI functions,
validates BAR metadata, and exposes a read-only probe interface plus
kernel-owned firmware staging.

The existing `HaikuDcn401DeviceLease` adapter is compiled into the kernel
add-on but is not currently wired into `DeviceOpen()`, `DeviceClose()`,
or device initialization. That is deliberate until the cleanup and MMIO
memory-type contracts are settled. Do not treat the presence of this class
as evidence that the device is currently owned or mapped.

Required next steps before enabling register access
----------------------------------------------------

1. Extend failure injection to cover all PCI command-register write/readback
   and acquisition rollback branches, including failures while restoring
   memory decoding.
2. Add a full Haiku kernel build that compiles the changed PCI bus manager and
   RDNA4 add-on together; portable tests only instantiate the extracted
   retry helper against fake node objects.
3. Integrate one stable lease object per PCI function in persistent driver
   state. Keep it alive until release is confirmed and block new operations
   while cleanup is pending. Do not acquire hardware merely to serve the
   existing read-only probe ABI.
4. Only after that, add register reads with BAR bounds/alignment checks.
5. Keep bus mastering disabled until a real DMA allocation/mapping and
   teardown path is available.
6. Validate boot and probe behavior on Haiku, then test Navi48 hardware.

Safety boundary
---------------

This stage must not enable bus mastering, PSP firmware boot, GPUVM, TMR
mapping, or display modesetting. PCI reservation plus BAR mapping is only
the beginning of safe hardware ownership; it is not proof that DMA, firmware,
or scanout resources are ready.


Failure-injection test coverage
-------------------------------

The portable workflow now compiles the actual
`kernel/haiku_pci_device.cpp` lease implementation against small test-only
Haiku API headers and fake PCI/area operations. This avoids testing a
parallel reimplementation of the lease logic. The test covers:

* BAR mapping failure after memory decoding was enabled, including rollback
  and reservation release.
* PCI command-register read failure during teardown, retention of pending
  state, and successful retry.
* BAR unmap failure, retention of the live mapping, and successful retry.
* PCI unreserve failure after mapping/configuration cleanup, retention of the
  reservation cookie, and successful retry.
* Preservation of memory decoding that was already enabled before acquire.
* Reservation failure without config-register access or an unreserve call.

The fake API layer is deliberately limited to the types and calls needed by
this lease translation unit; it is not a substitute for the real Haiku kernel
headers or device manager. The tests do not yet inject failures inside the
PCI bus manager's child/parent node unregister implementation itself. That
partial-node cleanup still requires a dedicated device-manager test.

The test is registered as
`Build and run Haiku RDNA4 PCI lease failure-injection tests` in
`.github/workflows/rdna4-portable-tests.yml`. It compiles with
`-Wall -Wextra -Werror`. This validates lease sequencing and retry state on
the host, but not the kernel ABI, real area mapping, or Navi48 hardware.


Composition-root teardown contract
----------------------------------

`HaikuRdna4Device::~HaikuRdna4Device()` now checks the result of
`Shutdown()` and then verifies `HasPendingCleanup()`. If either indicates
unfinished ownership, it calls the kernel panic path rather than silently
destroying the device composition root. This complements the lease-level
destructor guard: the device owner must retain the object and retry
`Shutdown()` after a reported cleanup failure. This is an intentional
fail-stop contract, not graceful recovery from a destructor; normal callers
must complete shutdown before deleting the object.


PCI reservation-node retry tests
--------------------------------

The bus-manager teardown branch is now factored through
`src/add-ons/kernel/bus_managers/pci/pci_unreserve_nodes.h`. The helper is
called by the production `pci_unreserve_device()` path and is also compiled
directly by a host-side fake-device-manager test. The tests cover:

* Driver-child unregister failure: the parent is not removed, the error is
  returned, and both temporary references are released.
* Driver-child removal followed by legacy-parent unregister failure: the
  driver child is absent on retry, and the helper still removes the parent.
* An already-missing child: parent cleanup proceeds normally.
* Unexpected child lookup failure: the error propagates and parent cleanup is
  not attempted.

The helper owns the legacy-node reference passed to it and releases that
reference on every return path. The caller retains responsibility for the
PCI node reference. The portable test validates the helper's production
control flow with fake nodes; it does not execute the full device manager,
node tree locking, or kernel reference-count implementation.

The portable workflow now runs this test and includes the PCI bus-manager
source/header/test paths in its push and pull-request filters. A full kernel
build is still needed to validate the helper's instantiation against the
actual device-manager types.

The device composition root's pending-cleanup predicate also explicitly
includes ownership of the PSP DMA staging buffer. Its destructor contract in
the header now matches the fail-stop implementation.


Persistent per-function ownership design
-----------------------------------------

The current kernel probe driver uses a fixed `sDevices[]` array for immutable
PCI/probe metadata and staged PSP firmware. Its `DeviceOpen()` cookie points
at one of those records, and `DeviceClose()` only releases the exclusive-open
count. These records are not yet hardware owners: they do not contain a
`HaikuRdna4Device`, do not acquire a PCI reservation, and do not map BAR5.
That separation is intentional for the read-only probe ABI.

When hardware access is integrated, use a distinct per-function owner with
these lifetime rules:

* Allocate or construct exactly one `HaikuRdna4Device` for each claimed PCI
  function. Its address must not change from the first successful
  `AcquirePci()` until the final successful `Shutdown()`, because the lease
  passes its own address to `reserve_device()` as the cookie.
* Keep the owner in driver-lifetime storage, not in an open cookie, stack
  variable, temporary ioctl context, or accelerant instance. Multiple opens
  must refer to the same function owner; they must not create competing
  leases.
* Serialize transitions for each function. A function may accept hardware
  operations only in the fully initialized state. Once shutdown begins or
  any cleanup operation fails, reject new hardware operations and allow only
  teardown retry.
* A failed `Shutdown()` must leave the owner allocated and its callback,
  PCI-module, reservation, and mapping dependencies alive. Do not clear the
  per-function slot, free the object, release dependencies, or reuse the
  slot until `Shutdown()` returns `B_OK` and `HasPendingCleanup()` is false.
* `DeviceClose()` must not destroy hardware ownership. Open/close controls
  access to the published interface; it is not the lifetime boundary for
  kernel PCI ownership.
* Driver unload must not discard a dirty owner. The unload path needs an
  explicit policy for outstanding opens and failed shutdown (for example,
  refuse/abort unload while ownership remains). A void `uninit_driver()`
  callback cannot report a recoverable teardown error to the device manager,
  so do not introduce fallible hardware ownership there without first
  establishing a safe unload contract.

Recommended state sequence:

`Discovered -> OwnerCreated -> PciAcquired -> RegistersReady -> Active`

Teardown transitions through `Stopping -> Clean`. Any failure during
teardown leaves the owner in `CleanupPending`; only a successful retry may
transition to `Clean` and permit destruction. Do not use a single boolean
that conflates "open", "initialized", and "owns PCI resources".

Before wiring this into the probe driver, resolve the unload contract and
add tests for stable owner identity, concurrent open/close/ioctl serialization,
shutdown failure retention, retry, and refusal to reuse a function slot while
cleanup is pending. Until then, keep the current probe ABI read-only and keep
the lease uninstantiated there.


Additional PCI command-register failure injection
--------------------------------------------------

The lease test now injects failures at individual PCI config accesses rather
than only using an all-reads/all-writes failure switch. New cases cover:

* Initial command-register read failure after reservation, verifying that
  acquisition releases the reservation without attempting a config write.
* A dropped memory-decode enable write, detected by the immediate readback,
  followed by rollback.
* A failed readback immediately after enabling memory decoding, followed by
  successful rollback of the saved command state and reservation.
* A dropped restore write during `Release()`, detected by restore readback;
  the lease retains its command/reservation state and a later retry restores
  the original memory-decode bit and releases the reservation.

These cases exercise the actual lease implementation with a fake PCI module.
They do not emulate PCIe posted-write timing, hardware-specific config-space
behavior, or a real device-manager reservation. The PCI module's write
callback returns void, so the reliable software-side failure signal available
here is the subsequent config readback.

Driver unload remains a hard integration gate
---------------------------------------------

The probe driver's current `uninit_driver()` callback returns void and frees
its kernel-owned PSP staging buffers. The current driver has no hardware lease
objects, so it does not yet need to coordinate a fallible PCI teardown there.
Before persistent owners are introduced, verify the device manager's module
reference and open-cookie lifetime guarantees for this driver type and define
how unload is prevented while any per-function owner is active or cleanup is
pending. Do not assume that a void unload callback can report a recoverable
`Shutdown()` failure. Do not add a hardware owner to the static probe table
until that unload policy is implemented and tested.


Legacy driver unload audit (source verified)
--------------------------------------------

The current RDNA4 probe is a legacy driver, not a driver-manager
`driver_module_info` implementation. Its exports are the legacy
`init_driver()`, `uninit_driver()`, `publish_devices()`, and
`find_device()` interface declared in `headers/os/drivers/Drivers.h`.
The device-manager source therefore uses the legacy path in
`src/system/kernel/device_manager/legacy_drivers.cpp`, not the
`device_node::InitDriver()/UninitDriver()` path in
`src/system/kernel/device_manager/device_manager.cpp`.

The legacy path has the following lifetime behavior:

* `load_driver()` loads the add-on with `load_kernel_add_on()`, resolves
  and invokes `init_driver()`, and caches the optional `uninit_driver()`
  and `uninit_hardware()` symbols.
* `LegacyDevice::InitDevice()` increments `driver->devices_used` when
  the published device becomes initialized. `UninitDevice()` decrements
  that count. When the count reaches zero and the driver's published-device
  list is empty, it calls `unload_driver()`.
* `republish_driver()` unpublishes devices no longer returned by
  `publish_devices()`. If no devices remain exported and
  `devices_used == 0`, it also calls `unload_driver()`.
* `unload_driver()` invokes `uninit_driver()` and
  `uninit_hardware()`, then unconditionally calls
  `unload_kernel_add_on()`. It has no status-returning callback contract
  through which the driver can veto unload or request a retry.

Although `Drivers.h` declares legacy `uninit_driver()` as returning
`void`, the legacy manager stores the symbol in an internal
`status_t (*)()` field; it does not use a callback result as an unload
veto. The callback is effectively non-fallible from the manager's point of
view. This is materially different from the module manager's
`get_module()/put_module()` reference counting and failed
`B_MODULE_UNINIT` handling in `src/system/kernel/module.cpp`: the current
legacy RDNA4 driver is loaded and unloaded through the legacy add-on path,
so those module-reference semantics do not protect its static owner state.

The separate device-manager driver interface does define
`B_KEEP_DRIVER_LOADED`, and `device_node::Register()` takes an additional
driver initialization reference for that flag. That mechanism does not
apply to this driver's current legacy exports, and it still does not turn
the legacy `uninit_driver()` callback into a recoverable shutdown gate.

Integration decision
--------------------

Do not add a fallible, persistent PCI lease to the current legacy driver's
static probe records yet. The legacy manager's `devices_used` count keeps
the legacy driver active while its device nodes are initialized, but the
manager can still reach `unload_driver()` after the published devices are
removed and that count reaches zero. At that point the manager cannot
honor a failed `Shutdown()` result or retain the add-on for a cleanup
retry.

In particular, returning an error from `DeviceClose()` is not established
as an unload veto: the manager's unload decision is made by its
`LegacyDevice::UninitDevice()` and `republish_driver()` paths, and the
legacy unload callback itself is void. Do not rely on an open cookie as the
lifetime anchor for a PCI reservation.

Before enabling hardware ownership, choose and implement one of these
architectural changes, then test its teardown semantics:

1. Move the hardware-owning path to a driver interface whose lifecycle can
   explicitly retain a stable driver owner until all device nodes and
   hardware resources are clean, with a verified removal/unload contract; or
2. Extend the legacy driver manager with an explicit, status-returning
   unload-preflight/teardown contract and tests proving that a failed
   preflight leaves the image and owner state resident and retryable.

A mere `B_KEEP_LOADED` flag in the legacy driver's `module_info`, an
open-count check, or a destructor panic is not a substitute for this
contract. Until the lifecycle change is implemented and tested, preserve
the read-only probe behavior and leave the PCI lease uninstantiated there.

Files inspected for this audit:

* `headers/os/drivers/Drivers.h`
* `headers/os/drivers/device_manager.h`
* `src/system/kernel/device_manager/legacy_drivers.cpp`
* `src/system/kernel/device_manager/device_manager.cpp`
* `src/system/kernel/device_manager/AbstractModuleDevice.cpp`
* `src/system/kernel/module.cpp`
* `src/add-ons/kernel/drivers/graphics/amdgpu_rdna4/driver.cpp`


Legacy unload preflight implementation
--------------------------------------

The device-manager audit has now been translated into an optional legacy
driver ABI extension. `headers/os/drivers/Drivers.h` declares
`status_t prepare_unload(void)` as an optional exported symbol. It does not
change `B_CUR_DRIVER_API_VERSION`; drivers that do not export the symbol
retain the previous unload behavior.

The legacy manager resolves and caches `prepare_unload` when loading an
add-on. Before invoking `uninit_driver()`, `uninit_hardware()`, or
releasing the image, `unload_driver()` runs the preflight. Any result other
than `B_OK` aborts teardown, leaves the image and callback pointers intact,
sets `unload_pending`, and returns the error. The internal type of
`uninit_driver` was also corrected to `void (*)(void)`, matching the
public legacy driver declaration.

All legacy unload routes were reviewed and gated:

* Device uninitialization retains the image on refusal and records the
  pending state.
* Republish/unpublish teardown propagates the refusal instead of reporting
  success.
* Binary reload checks the old image's preflight before loading a replacement;
  it cannot overwrite a driver with pending cleanup.
* A subsequent driver event retries pending unloads. An explicit
  `legacy_driver_rescan()` also retries a pending unload without first
  recreating unpublished nodes.
* A new device initialization retries pending cleanup first and rolls back
  its initialization count if the retry fails, so it cannot open against a
  driver whose hardware owner is still in cleanup-pending state.

The shared helper is
`src/system/kernel/device_manager/legacy_driver_unload.h`; its portable
test is
`src/system/kernel/device_manager/tests/legacy_driver_unload_test.cpp`.
The test covers legacy drivers with no preflight symbol, successful callback
ordering, refusal with no teardown callbacks or image release, and successful
retry after a refusal. The workflow now includes the device-manager paths and
the public legacy driver header in its path filters and runs this test.

Persistent RDNA4 owner integration
-----------------------------------

The probe driver now creates one stable `HaikuRdna4Device` composition root
for each accepted PCI function in driver-lifetime storage. The owner pointer
is separate from the `DeviceOpen()` cookie; opening or closing the published
probe node does not construct or destroy hardware ownership. Allocation
failure skips that probe entry rather than publishing a device without its
owner.

The RDNA4 driver's exported `prepare_unload()` now:

* Acquires the firmware-staging semaphore and refuses unload while any
  per-function open count is nonzero.
* Calls `Shutdown()` on every persistent owner through
  `kernel/owner_lifecycle.h`.
* Refuses unload if any `Shutdown()` fails or
  `HasPendingCleanup()` remains true.
* Sets an unloading gate before releasing the semaphore, preventing new
  opens between successful preflight and `uninit_driver()`.

Only after successful preflight does `uninit_driver()` delete the owners and
free staged firmware buffers. Each owner destructor repeats the shutdown
check, which is expected to be idempotent after a successful preflight.

The owner objects are currently inert: `init_driver()` does not call
`AcquirePci()`, map BAR5, enable PCI decoding, or access GPU registers.
This change establishes stable lifetime storage and connects it to the
retryable unload gate; it does not activate the GPU or complete hardware
bring-up.

The new portable test
`src/add-ons/accelerants/amdgpu_rdna4/tests/owner_lifecycle_test.cpp`
covers multiple owners, failure on a later owner, retry of all owners,
successful status with residual cleanup, and error propagation. The existing
RDNA4 probe syntax check compiles the new callback and owner wiring. The
portable tests do not emulate devfs node locking or real image unloading,
and the changed legacy device-manager translation unit still requires a full
Haiku kernel build for definitive compile/runtime validation.


Explicit PCI lease control ABI
------------------------------

The versioned device ABI is now minor version 3 and defines four additional
ioctls:

* `RDNA4_IOCTL_ACQUIRE_PCI` explicitly reserves the PCI function and maps
  validated BAR5 through the persistent owner. It is never invoked by
  enumeration or `DeviceOpen()`.
* `RDNA4_IOCTL_RELEASE_PCI` calls the owner's retryable `Shutdown()`
  without destroying the owner object.
* `RDNA4_IOCTL_GET_HARDWARE_STATE` reports PCI-reserved, MMIO-mapped, and
  cleanup-required flags. It does not return a physical BAR address or kernel
  mapping pointer.
* `RDNA4_IOCTL_READ_TMR_SNAPSHOT` returns IFWI readiness, VRAM size, and
  scratch-register values in a fixed-width structure. It is read-only and
  requires an acquired DCN401 mapping.

All four operations serialize on the probe driver's firmware semaphore.
Acquisition is rejected if the BAR metadata is invalid, the PCI module or
owner is unavailable, or unload has begun. Device opens and the mutating PSP
staging, PCI acquire, and PCI release ioctls require effective UID 0; this is
necessary because devfs publishes ordinary legacy device nodes with mode
0666 by default. Device-info, hardware-state, and TMR snapshot queries are
read-only for privileged callers. The lease path still does not enable PCI
bus mastering. No PSP command, firmware boot, GPU reset, TMR memory mapping,
or display modeset is part of these ioctls.

The portable ABI test validates the new state structure and versioned header.
The lease failure-injection suite continues to test the actual
`HaikuDcn401DeviceLease` implementation. The RDNA4 probe syntax check covers
the ioctl dispatch and owner wiring. This is a controlled PCI/MMIO ownership
foundation, not yet a validated register-programming or scanout path; real
Navi48 testing and a full Haiku kernel build remain outstanding.


The explicit DCN401 PCI acquire and TMR snapshot paths are currently
restricted to Navi48 IDs. Navi44 remains enumerated for probe metadata only;
the branch does not assume that its display IP and register map are identical
to DCN 4.0.1. This gate stays in place until Navi44 display IP compatibility
is independently established.


SR-IOV virtual-function handling is not implemented in this probe path.
The current TMR snapshot call uses the physical-function IFWI readiness
polling behavior. Do not add VF PCI IDs to the supported table until the
driver can identify VFs and select the correct VF-specific discovery path.


IP Discovery TMR address-space resolution
-----------------------------------------

The Navi48 discovery resolver now follows the upstream AMDGPU address-space
contract. Linux derives `is_tmr_in_sysmem` from the validated
`RCC_CONFIG_MEMSIZE` value (after the VF-specific `RCC_HW_DEBUG` fallback):
zero selects system memory and nonzero selects VRAM. It then prefers a valid
default VRAM discovery signature, otherwise uses the PSP-published
`DRIVER_SCRATCH_2` size and `DRIVER_SCRATCH_0/1` address, and finally uses
the ACPI TMR range when VRAM and scratch metadata are absent. The source is
`drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c` in upstream Linux.

The Haiku register snapshot now carries this address-space classification
into `DiscoveryTmrInputs`. A scratch descriptor with nonzero VRAM size is
range-checked against VRAM and reserved in the VRAM allocator. A scratch
descriptor with zero VRAM size is treated as a firmware-owned, read-only
system-memory range and mapped through the system-memory reader; it is not
passed to the VRAM allocator. The ACPI fallback remains a separate
system-memory path. Unknown address spaces and overflowed ranges remain
rejected.

This is a source-level alignment and portable-test change. It does not add a
system-memory reservation API, enable VF discovery, or prove that a physical
Navi48 platform publishes valid scratch/ACPI metadata. Hardware validation
and full Haiku kernel/add-on build remain outstanding.


System-memory scratch TMR safety gate
-------------------------------------

Although upstream AMDGPU classifies a zero-VRAM scratch TMR as system memory,
that register-derived classification does not independently prove that the
physical pages are reserved from Haiku's general allocator. The resolver now
requires `systemMemoryTmrRangeReserved` before allowing the read-only mapping.
The register snapshot reader never sets this trust flag. The x86-64 EFI boot
path preserves the complete typed EFI descriptor list in
`kernel_args.reserved_memory`; the kernel copies it during `vm_page_init()`
and exposes a read-only `vm_is_firmware_reserved_range()` query. The
system-memory TMR reader checks that query again immediately before mapping.


Reservation gate clarification
------------------------------

The `systemMemoryTmrRangeReserved` gate applies to both PSP scratch-register
system-memory TMRs and the ACPI fallback. The register snapshot reader does not set this flag. The acquisition
coordinator obtains it automatically from the active reader's
`IsSystemMemoryRangeReserved()` method; the resolver never trusts a caller's
pre-set value. The earlier address-space section describes source
classification, not authorization to map those pages.


EFI reserved-memory validation implementation
----------------------------------------------

The validator requires kernel-args version 2, a complete descriptor list
tagged as x86-64 EFI, valid page-aligned non-overflowing descriptors, and
complete page-rounded coverage by either UEFI `EfiReservedMemoryType` (0) or
`EfiACPIMemoryNVS` (10). It rejects incomplete or truncated maps, ACPI
reclaim memory, MMIO, usable loader/conventional memory, descriptor overlaps,
gaps, and arithmetic overflow. The system-memory mapping adapter repeats the
check immediately before calling `map_physical_memory()`.

The bootstrap builder does not claim that a range is reserved.
`AcquireIpDiscovery()` obtains the proof from the active reader's
`IsSystemMemoryRangeReserved()` method immediately before resolution; the
Haiku reader implements this with the kernel query. A caller-supplied trust
boolean is overwritten and cannot bypass the check. The system-memory path
remains unavailable on BIOS and other boot modes that do not provide a complete typed EFI map;
those configurations fail closed. This is a validation-only query: it does
not change page states or dynamically reserve pages, because Haiku's
`vm_mark_page_range_inuse()` is an early-boot-only operation.

Portable tests cover descriptor types and cache attributes, page
rounding, adjacent ranges, gaps, overlap, malformed descriptors, incomplete
maps, and overflow. Discovery acquisition tests also verify that PSP
scratch-register and ACPI system-memory TMR paths both require the active
reader's reservation proof and ignore caller-supplied trust flags. The full
Haiku kernel/add-on build and Navi48 hardware validation remain outstanding.


EFI memory cache-attribute validation
-------------------------------------

The physical-memory validator now carries EFI descriptor attributes through
the boot handoff and requires the EFI write-back cacheability attribute for
system-memory TMR mappings. The RDNA4 system-memory reader creates a normal
write-back kernel mapping; accepting a reserved descriptor marked UC, WC, WT,
or UCE could create an unsafe cacheability alias. The validator therefore
rejects non-WB cache types while continuing to allow unrelated descriptor
attributes. This is deliberately fail-closed; unsupported or missing cache
attributes prevent system-memory TMR mapping.
