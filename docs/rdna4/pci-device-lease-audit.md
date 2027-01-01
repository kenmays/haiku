RDNA4 PCI device lease audit
=============================

Review baseline
---------------

Branch: `rdna4/dcn401-hdmi-frl-foundation`
Reviewed commit before this report:
`ba26b281e85e2f532ba491b36d974a6231171663`

This audit examines the Haiku PCI bus manager and the RDNA4 BAR5 lease
adapter. It is a source-level review; it does not claim a Haiku kernel build
or hardware validation.

Sources inspected
-----------------

* `headers/os/drivers/PCI.h`
* `src/add-ons/kernel/bus_managers/pci/pci.cpp`
* `src/add-ons/kernel/bus_managers/pci/pci_module.cpp`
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
and unregisters the driver and legacy nodes. The implementation currently
does not propagate the return values from both unregister calls: it assigns
the status but proceeds and returns `B_OK` after the calls. Therefore a
successful `unreserve_device()` return is not a strong proof that every
device-manager node was actually removed. This is a Haiku PCI bus-manager
behavior to account for, not something the RDNA4 driver can fix locally.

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

`MapDcn401RegisterBar()` uses `map_physical_memory()` with kernel
read/write area permissions. The mapping helper validates BAR5, nonzero
base, page alignment, size, and end-address overflow. It does not set an
explicit memory type in the shown call. Before any register access is
enabled, the implementation must establish the correct uncached/device
memory attribute through Haiku's supported VM memory-type interface and
verify architecture-specific semantics. A normal cacheable RAM mapping is
not acceptable for device registers. This audit does not assume that
`map_physical_memory()` automatically selects a safe MMIO cache policy.

The PCI bus manager itself maps I/O-port ranges with the same basic
`map_physical_memory()` permissions on non-x86 architectures; that is not
proof that the same mapping policy is correct for an AMD GPU MMIO BAR on
x86-64. Confirm the x86 PAT/MTRR and Haiku VM memory-type path before
register access.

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

1. Resolve the destructor contract: require explicit successful release and
   ensure no path destroys an object with pending cleanup.
2. Verify the x86-64 MMIO memory type API and set the correct device/uncached
   policy for the complete BAR mapping.
3. Add a mockable PCI operations layer so reserve, command-register reads
   and writes, mapping, unmapping, and unreserve failures can be tested.
4. Test every partial-acquisition rollback and every retryable release
   failure, including failed map after memory decode was enabled.
5. Integrate one stable lease object per PCI function. Keep the object alive
   until release is confirmed and block new opens while cleanup is pending.
6. Only after that, add register reads with BAR bounds/alignment checks.
7. Keep bus mastering disabled until a real DMA allocation/mapping and
   teardown path is available.
8. Add a separate full Haiku kernel add-on build and boot test; portable
   helper tests do not validate kernel ABI or VM mapping behavior.

Safety boundary
---------------

This stage must not enable bus mastering, PSP firmware boot, GPUVM, TMR
mapping, or display modesetting. PCI reservation plus BAR mapping is only
the beginning of safe hardware ownership; it is not proof that DMA, firmware,
or scanout resources are ready.
