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

Important unresolved lifecycle hazard
--------------------------------------

The lease destructor calls `Release()` and discards its return status.
That is not a safe failure-recovery contract: if unmapping, command-register
restoration, or unreservation fails, the object can be destroyed while it
still contains the state required for a retry. The class comment already
requires callers to keep the object alive and retry `Release()` after
failure, but the destructor's best-effort call cannot enforce that rule.

Until a robust owner exists, the driver must explicitly call `Release()`
and confirm `HasPendingCleanup() == false` before destroying the lease or
unloading the driver. The current probe driver does not instantiate this
lease, so this issue is isolated to the adapter and is not yet an active
driver teardown failure. A future integration must make lease lifetime part
of the persistent per-device state and must not discard that state after a
failed cleanup.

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

1. Add a mockable PCI/area operations layer so reserve, command-register
   reads and writes, mapping, unmapping, and unreserve failures can be tested.
2. Test every partial-acquisition rollback and every retryable release
   failure, including failed map after memory decode was enabled and partial
   device-manager child/parent unregister.
3. Integrate one stable lease object per PCI function. Keep the object alive
   until release is confirmed and block new opens while cleanup is pending.
4. Only after that, add register reads with BAR bounds/alignment checks.
5. Keep bus mastering disabled until a real DMA allocation/mapping and
   teardown path is available.
6. Add a separate full Haiku kernel add-on build and boot test; portable
   helper tests do not validate kernel ABI or VM mapping behavior.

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
