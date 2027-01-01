Haiku internals documentation review for RDNA4
================================================

Review baseline
---------------

Reviewed against branch `rdna4/dcn401-hdmi-frl-foundation`, commit
`dbbb19d94963c9041ec5316946ddd5d7de3b642d`.

This is a source-correlated review of the in-tree Haiku internals documentation
relevant to the AMD RDNA4/Navi48 driver. It is not a claim that the internals
book is a complete kernel specification. The book itself explicitly says that
work has just started and that sections are incomplete or missing.

Primary documents reviewed:

* `docs/develop/index.rst`
* `docs/develop/drivers/basics.rst`
* `docs/develop/kernel/index.rst`
* `docs/develop/kernel/device_manager_introduction.rst`
* `docs/develop/kernel/boot/boot_process_specs.rst`
* `docs/develop/busses/agp_gart/ReadMe.rst`
* `docs/develop/servers/app_server/graphics.rst`
* `docs/develop/servers/app_server/DisplayDriver.rst`
* `docs/develop/kernel/vm/swap_file_support.rst`

The relevant source contracts were cross-checked against
`headers/os/drivers/Drivers.h`, `headers/os/drivers/PCI.h`,
`headers/os/add-ons/graphics/Accelerant.h`,
`headers/private/kernel/boot/kernel_args.h`, and the RDNA4 probe driver.

Documentation quality and reliability
--------------------------------------

The top-level internals index is the right starting point for contributors,
but it warns that the documentation is incomplete. Treat it as an orientation
guide, not as an authoritative API contract. For driver implementation,
public/private headers and working in-tree drivers must take precedence over
prose when they differ.

The current kernel table of contents has only a small set of kernel topics:
system calls, device manager, obsolete PnP manager, swap, architecture and
boot. There is no complete internals chapter for physical-memory ownership,
DMA/IOMMU APIs, PCI resource allocation, ACPI evaluation, interrupt/MSI
lifecycle, or graphics device/accelerant contracts. Those omissions matter
directly to this project.

Findings
--------

1. Legacy driver documentation is the applicable driver model today

`docs/develop/drivers/basics.rst` describes the BeOS-style entry points and
devfs device hooks. This matches the RDNA4 probe driver, which exports
`init_hardware()`, `init_driver()`, `uninit_driver()`,
`publish_devices()`, `find_device()`, and `api_version`, and uses the
legacy `device_hooks` table.

The source header `headers/os/drivers/Drivers.h` identifies these as legacy
hooks and defines `B_CUR_DRIVER_API_VERSION` as 2. The documentation's
instruction to set `B_CUR_DRIVER_VERSION` is stale/wrong for this header;
the current symbol is `B_CUR_DRIVER_API_VERSION`. The sample hook prototype
also contains a punctuation typo (`const char* name.`).

The new device-manager chapter describes a separate `driver_v1` /
`device_v1` module architecture. It calls that architecture a moving target.
It should not be mistaken for the legacy hooks used by this RDNA4 branch.
A future conversion should be a deliberate device-manager integration, not
an accidental mixture of the two models.

2. The device-file and memory-sharing model is important

The driver basics document says device files are not directly mmap-able and
that drivers typically expose an area ID through an ioctl for mapped data.
That is the correct design direction for a graphics device: keep privileged
hardware operations in the kernel driver, and explicitly share only the
required memory areas with the user-space accelerant.

The current RDNA4 driver is still a probe/staging interface. Its device ioctl
copies firmware handoff data into kernel-owned memory and retains no user
pointer. It does not yet expose a framebuffer or register mapping, and it
does not publish an accelerant signature. This is consistent with its
probe-only status; it is not yet a usable display driver.

3. The accelerant contract is defined by the header, not the old
   DisplayDriver class note

`docs/develop/servers/app_server/graphics.rst` gives a useful high-level
description: app_server discovers devices under `/dev/graphics`, asks for
an accelerant signature, loads the matching accelerant add-on, and calls its
hooks. It also describes the intended split between a small kernel driver
and higher-level accelerant logic.

The normative hook list is in
`headers/os/add-ons/graphics/Accelerant.h`. It defines accelerant API
version 1 and required initialization, clone, mode-list, set/get mode,
framebuffer configuration, pixel-clock, and engine synchronization hooks.
The 2D drawing hooks are optional. The RDNA4 software renderer can therefore
provide correct CPU rendering first, while hardware 2D acceleration remains
optional and can be added only after stable modesetting and memory sharing.

`docs/develop/servers/app_server/DisplayDriver.rst` documents an app_server
internal `DisplayDriver` class and its drawing methods. It is not the
kernel-driver/accelerant ABI and should not be used as the implementation
specification for a modern graphics accelerant. Treat it as internal
historical architecture documentation.

4. The GART note is explicitly not an AMD implementation guide

`docs/develop/busses/agp_gart/ReadMe.rst` explains the basic GART/GTT
concept, but says the in-tree implementation is for Intel graphics and that
other drivers have implemented GTT management themselves. It does not define
a generic IOMMU, DMA mapping, GPU virtual-address, page-table invalidation,
or fence API.

Consequently, the RDNA4 design must not infer that Haiku provides an AMD
GPUVM/GART service merely because the GART document exists. Before GPU
command submission, this project still needs a defined and tested path for
DMA-capable allocations, GPU virtual address mapping, page-table updates,
invalidation, synchronization and teardown. Until then, keep GPU execution
and bus mastering disabled.

5. PCI documentation is too thin for resource ownership decisions

The internals book does not provide a complete PCI driver/resource chapter.
The current PCI module contract is in `headers/os/drivers/PCI.h`. It exposes
device enumeration, config-space access, BAR metadata, capability discovery,
MSI/MSI-X operations, power-state calls, and `reserve_device()` /
`unreserve_device()`.

The current RDNA4 probe driver reads PCI metadata and validates the register
BAR description, but deliberately does not reserve the GPU, map BARs, enable
bus mastering, or program hardware. That boundary should remain until the
resource acquisition and teardown sequence is implemented and tested. A
successful BAR lookup is not itself proof that the driver owns the device.

6. Boot documentation does not describe the new typed memory handoff

`docs/develop/kernel/boot/boot_process_specs.rst` is a high-level boot-flow
document, dated from 2002 with a 2021 version note. It explains that the
loader passes a special structure to the kernel, but it does not specify
current `kernel_args` layouts, version compatibility, EFI descriptor
preservation, or physical-memory provenance.

The current branch's `kernel_args.h` defines version 2, retains the version 1
layout boundary, and appends typed firmware memory descriptors. The
documentation therefore needs a dedicated ABI section covering version and
size validation, v1 compatibility, descriptor provenance, capacity overflow,
and the fact that structurally valid EFI descriptors do not by themselves
prove that a physical range is safe RAM.

For the XCC TMR path, the existing
`docs/rdna4/xcc-tmr-memory-eligibility.md` correctly records the conservative
policy: no EFI descriptor type alone authorizes a TMR mapping. Independent
physical-memory corroboration and an exclusive kernel ownership mechanism
are still required. Do not weaken this policy based on the high-level boot
document.

7. VM documentation does not cover reserved-page leasing

The kernel internals contents include swap-file implementation notes, but no
complete physical-page allocator/VM ownership guide. The swap document is
useful for its own topic and should not be treated as a general VM API
specification.

Source inspection of the VM implementation has already established that
`vm_mark_page_range_inuse()` reaches an early-startup path which asserts
`gKernelStartup` when it removes free/clear pages. It is not a runtime
graphics-driver lease API. `vm_map_physical_memory()` creates a mapping; it
does not establish that the range is RAM, reserved, exclusive, or safe to
access. A future TMR lease needs a kernel-owned runtime or boot-time
reservation design, with release semantics that never return firmware-owned
pages to the general allocator.

8. ACPI and platform discovery need source-level contracts

The reviewed internals index has no dedicated ACPI evaluation or firmware
resource ownership chapter. The XCC DSM adapter therefore must be checked
against Haiku's actual ACPI module header and implementation, not against
generic ACPI assumptions. Keep the current adapter read-only and bounded.
A DSM-reported address is firmware metadata, not a memory ownership grant.

RDNA4 implementation consequences
---------------------------------

The documentation review supports the existing conservative architecture:

* Keep the kernel driver probe-only until PCI reservation, BAR mapping,
  interrupt lifecycle, DMA and teardown are implemented.
* Keep firmware parsing and policy in testable code; keep privileged hardware
  access in the kernel.
* Keep the accelerant as a separate user-space add-on using the documented
  hook ABI and area-based sharing.
* Bring up CPU framebuffer rendering before enabling GPU command submission.
* Do not enable TMR mapping, PSP firmware boot, GPUVM, or display register
  programming merely because a mapping/API call succeeds.
* Treat DisplayPort/HDMI protocol specifications and AMD Display Core source
  as hardware/protocol references; Haiku headers and working Haiku drivers
  define the OS integration contract.

Recommended documentation improvements
---------------------------------------

Priority 1:

* Correct `B_CUR_DRIVER_VERSION` to `B_CUR_DRIVER_API_VERSION` in the
  legacy driver basics page and fix the hook prototype typo.
* Add a current graphics-driver chapter covering the kernel driver,
  `/dev/graphics`, accelerant signature discovery, hook requirements,
  cloning, shared areas, framebuffer configuration, and software-renderer
  fallback.
* Add a PCI resource ownership chapter documenting reservation, BAR mapping,
  config-space access, MSI/MSI-X and cleanup expectations.

Priority 2:

* Extend the boot specification with the current `kernel_args` ABI and
  platform-specific EFI/BIOS handoff limitations.
* Add a VM/physical-memory chapter distinguishing mapping, allocator
  ownership, wired pages, firmware reservations, and runtime page leasing.
* Add an ACPI module chapter covering evaluation buffers, object ownership,
  method argument/result lifetime, and firmware-data trust boundaries.

Priority 3:

* Add a DMA/GPUVM chapter defining the supported Haiku facilities and
  explicitly identifying what must be implemented by a graphics driver.
* Update the GART note to distinguish Intel GTT implementation from generic
  IOMMU and AMD GPUVM responsibilities.
* Mark old app_server `DisplayDriver` material as internal/historical and
  link it to the current accelerant contract.

Validation status
-----------------

This review is a documentation and source-contract audit. It does not
represent a full Haiku build, a boot test, an accelerant load test, or
Navi48 hardware validation. The RDNA4 driver remains probe-only.
