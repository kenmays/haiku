# AMDGPU vs AMDGPU-PRO feature and PCI-ID audit

Audit scope: Haiku RDNA4 branch `rdna4/dcn401-hdmi-frl-foundation`, Linux AMDGPU kernel driver, and AMD Radeon Software for Linux / AMDGPU-PRO packaging. This is an implementation-gap audit, not a claim that every upstream feature is portable to Haiku.

## Executive conclusions

1. **AMDGPU and AMDGPU-PRO do not have separate kernel PCI-ID namespaces.** AMDGPU is the kernel-mode driver. The historical Pro stack layers proprietary userspace components over the same base kernel and accelerated-graphics drivers. AMD's installer documentation lists the Pro stack as base kernel/accelerated graphics + Pro OpenGL, Pro OpenCL and Pro Vulkan; the All-Open stack uses Mesa OpenGL and Mesa multimedia.
2. **A Pro product compatibility list is not a kernel PCI-ID table.** It names validated product SKUs and OS/release combinations. It cannot be used to infer additional PCI IDs or kernel support beyond the shared AMDGPU kernel driver.
3. **The Haiku table currently contains three RDNA4 IDs.** Only `1002:7550` is a display candidate. `1002:7551` (Navi 48 AI PRO) and `1002:7590` (Navi 44) are probe-only. ASIC identification is not proof of board connector routing, PHY configuration, firmware compatibility, or DCN register compatibility.
4. **A code audit found an allowlist enforcement defect.** The PCI table marked 7551 as probe-only, but the kernel driver's acquire and TMR-snapshot checks previously tested only the Navi48 ASIC family. That permitted 7551 to enter the same BAR-acquire/snapshot path as 7550. This has now been corrected: both operations require the explicit display-qualified PCI-ID flag and reject probe-only IDs.
5. **The current Haiku driver is still not a full AMDGPU port.** It can enumerate the supported PCI functions, report probe metadata, stage PSP firmware, and explicitly acquire/release a qualified Navi48 PCI function. It does not yet initialize the GPU, boot PSP, initialize the complete IP-block stack, manage GPU virtual memory/queues, or provide a live display accelerant.

## AMDGPU and AMDGPU-PRO: what is actually different?

| Area | AMDGPU kernel driver | Historical AMDGPU-PRO stack | Haiku consequence |
|---|---|---|---|
| PCI enumeration / ASIC selection | Kernel driver owns PCI matching and ASIC/IP selection | Uses the same base kernel driver; no separate Pro-only kernel PCI namespace | Maintain one authoritative Haiku ASIC/PCI table; never copy a Pro product list into it |
| PSP / SMU / firmware | Kernel driver coordinates firmware loading, security processor, power and IP initialization | Depends on the same kernel/firmware foundation | Port firmware sequencing and IP-version selectors from matching upstream AMDGPU; Pro userspace cannot replace missing kernel bring-up |
| VRAM, GTT, GPUVM, TTM | Kernel memory manager, page tables, mappings, eviction and synchronization | Uses kernel memory interfaces | Haiku still needs its own safe VRAM/GTT/GPUVM and allocation/lifetime implementation |
| GFX / SDMA / queues | Kernel initializes engines, rings, interrupts, fences, scheduling and recovery | Userspace submits through kernel ABI | No full graphics/compute execution path in current Haiku driver |
| Display / DCN / DMUB | Kernel Display Core owns display resource construction, link/PHY, HPD, modeset and atomic state | Pro components consume the same kernel display interfaces | Portable DP/HDMI parsing and training logic is not equivalent to a live DCN401 display pipeline |
| OpenGL | Kernel provides DRM/GEM/synchronization services; userspace implementation is Mesa RadeonSI or historical Pro OpenGL | Proprietary Pro OpenGL was a userspace component | Haiku has a CPU 2D renderer foundation; no RadeonSI-compatible DRM ABI or Pro OpenGL port |
| Vulkan | Kernel provides submission/memory/synchronization primitives; userspace is Mesa RADV or historical AMDVLK/Pro Vulkan | Proprietary Vulkan was a userspace component in older Pro bundles | No Haiku Vulkan ICD or GPU submission ABI |
| OpenCL / HIP / ROCm | Kernel KFD and memory/queue interfaces are required for supported compute configurations | Pro OpenCL used PAL and/or legacy compute stacks; modern ROCm/HIP is a separate evolving userspace stack | No KFD-equivalent, GPU compute queues, SVM, or OpenCL runtime |
| Video | VCN/JPEG firmware, kernel blocks, userspace VA-API/AMF or Mesa multimedia | AMF was historically bundled; later releases transition to VA-API/Mesa multimedia | No Haiku VCN encode/decode pipeline or media framework integration |
| Power, thermal, RAS, virtualization | SMU, runtime PM, clocks, thermal, RAS, reset, SR-IOV and XGMI where supported | Primarily kernel/platform services, with userspace control/monitoring layers | These are future kernel stages, not PRO-specific features |

### Release-version interpretation

- AMD's installer documentation describes **Pro** and **All-Open** as stack variants over a shared base kernel/accelerated-graphics layer. AMD's current Linux download matrix lists RX 9000 and Radeon PRO AI R9000 families, but it does not publish a separate Pro kernel PCI-ID table.
- AMD Software: PRO Edition 25.Q3 release notes identify that release as the final release containing Pro driver components and the final release supporting RDNA1/RDNA2 in those components. Its product compatibility table is a SKU-level validation list, not an independent PCI-ID list.
- AMD's 25.20.3 Radeon Software for Linux release notes state that the release composition is exclusively open-source: Mesa Vulkan is officially supported alongside Mesa OpenGL and multimedia; proprietary AMD OpenGL/Vulkan and AMF are no longer included.
- Consequently, use **AMDGPU kernel source + Mesa/RADV/RadeonSI + firmware interfaces** as the primary architecture and hardware-support reference. Use old Pro releases only to understand historical userspace feature coverage or vendor-specific behavior. Do not treat an old Pro bundle's model list as the authoritative current hardware-ID source.

## Haiku RDNA4 PCI-ID inventory

All IDs below use AMD vendor ID `1002`.

| PCI ID | ASIC classification in Haiku | Haiku flag | Hardware access policy | Assessment |
|---|---|---|---|---|
| `1002:7550` | Navi 48 / GC 12.0.1 / gfx1201 | `RDNA4_PCI_DISPLAY_CANDIDATE` | Explicit PCI acquire and TMR snapshot allowed, subject to BAR and lease validation | Initial display-development target; not yet a fully working display device |
| `1002:7551` | Navi 48 / GC 12.0.1 / gfx1201 | `RDNA4_PCI_PROBE_ONLY` | Probe/info only; PCI acquire and TMR snapshot rejected | AI PRO board/firmware/display qualification remains required |
| `1002:7590` | Navi 44 / GC 12.0.0 / gfx1200 | `RDNA4_PCI_PROBE_ONLY` | Probe/info only; PCI acquire and TMR snapshot rejected | Do not enable DCN401 path until Navi44 display IP and board compatibility are verified |

### PCI allowlist correction made in this audit

The previous driver implementation compared only `pciId->asic == Navi48` in `RDNA4_IOCTL_ACQUIRE_PCI` and `RDNA4_IOCTL_READ_TMR_SNAPSHOT`. That ignored the more restrictive flags in `pci_ids.cpp`, so 7551 was not actually probe-only.

The branch now centralizes the policy in `IsRdna4DisplayQualified()`. It returns true only when all conditions hold:

- the ID exists;
- the ASIC is Navi48;
- `RDNA4_PCI_DISPLAY_CANDIDATE` is set; and
- `RDNA4_PCI_PROBE_ONLY` is not set.

Both PCI acquire and TMR snapshot now use this helper. The PCI-ID host test checks that 7550 is qualified while 7551, 7590 and null are rejected. This is a policy correction, not a claim that 7550 has completed hardware validation.

### Upstream kernel PCI-match alignment warning

The live pciutils `pci.ids` mirror currently identifies these three RDNA4 display
device IDs under AMD vendor 1002: 7550, 7551 and 7590. That is a naming database,
not proof that a particular kernel release binds the devices.

In the upstream `torvalds/linux` `drivers/gpu/drm/amd/amdgpu/amdgpu_drv.c`
snapshot inspected for this audit, the PCI match table did not expose matching
`PCI_DEVICE(0x1002, 0x7550/0x7551/0x7590)` entries. At the same time, AMD's
current Linux download page lists Radeon RX 9000 and Radeon PRO AI R9000
product families. The vendor product page does not itself publish the kernel
PCI match table. Treat this as a **version/source alignment item**: before
asserting upstream kernel support for a specific ID, pin and inspect the exact
AMD kernel package/tag used for that release and verify that its PCI match
table and runtime driver binding include the ID. Do not use `pci.ids` or a
Pro SKU compatibility table as a substitute for that check.

The pciutils database currently shows the three IDs above; it does not show
7580/7581/7591/75a1/75b0 as AMD Navi44/Navi48 graphics IDs. Do not add those
numbers based on third-party hardware-name lists without a primary PCI-ID
database entry and matching AMDGPU driver evidence.

### ID-table maintenance rules

- Keep exact PCI device IDs, ASIC family, and qualification flags in `kernel/pci_ids.cpp`; do not infer a device ID from a retail product name.
- Cross-check each new ID against the current pciutils `pci.ids` database, AMD product/release documentation, and upstream AMDGPU's matching kernel tag.
- Keep subsystem vendor/device IDs as recorded device metadata. Add subsystem-specific allowlisting only when a real board-specific difference requires it; do not fabricate subsystem IDs.
- Do not mark a device display-qualified merely because Linux recognizes its ASIC. Confirm the display IP version, BAR layout, firmware selector, connector/PHY routing, HPD/AUX/DDC path and board-level power/reset behavior.
- Keep unsupported IDs absent rather than adding broad wildcard ranges. Unknown revisions must remain unbound until reviewed.
- Re-run PCI classification, probe-info, driver syntax and hardware-access gating tests whenever the table changes.

## Haiku implementation gaps against upstream AMDGPU

Priority order for the Navi48 / DCN401 target:

### P0 — complete before enabling a real display device

- **PSP lifecycle:** connect the validated SOS/TA handoff to a persistent device owner and implement a bounded, failure-safe PSP boot transaction. Firmware staging alone is not firmware execution.
- **IP initialization:** perform ASIC/IP discovery and initialize the Navi48-specific NBIO, PSP, SMU, GMC, GFX, SDMA, VCN and DCN/DMUB blocks in upstream dependency order. The current driver does not do this.
- **Memory management:** implement VRAM discovery and mapping, GTT, GPU page tables/GPUVM, BO allocation, TTM-equivalent placement/eviction, synchronization and safe CPU mappings. The current VRAM range allocator is not a GPU memory manager.
- **Interrupts and execution:** implement IH/interrupt handling, ring buffers, fences, scheduler, timeout handling, reset/recovery and GPU command submission. No GPU execution path is currently exposed.
- **DCN401 runtime display path:** port the exact Navi48 resource pool and DMCUB lifecycle, clocks, pipes, planes, stream encoder, link encoder, PHY programming, HPD, AUX/DDC, audio and atomic modeset rollback. Current AUX and protocol components do not constitute this full path.
- **Accelerant integration:** create the live Haiku accelerant/device ABI integration, shared framebuffer/scanout ownership, mode enumeration, modeset, DPMS, vblank and Screen/app_server integration. The current kernel add-on remains probe-oriented and does not publish a working accelerant.

### P1 — important platform completeness

- SMU clock/voltage/fan/thermal and power-gating support; runtime power management and suspend/resume.
- GPU reset and fault recovery, RAS/error reporting and safe device removal.
- HDMI FRL source-side PHY/FEC/video packet programming and end-to-end training; DP UHBR source PHY/FEC and full link training. Portable sink-capability parsing and training coordinators need real hardware backends.
- VCN 5.x decode/encode, JPEG, audio display engine integration and Haiku media-framework adapters.
- Multi-head/resource allocation, MST where supported, hot-plug event delivery, color management, gamma/LUT, cursor and overlay planes.
- PCIe power management, MSI/interrupt routing, Resizable BAR policy and board-specific quirks.

### P2 — advanced compute / enterprise features

- GFX12 compute queues, user queues, KFD-equivalent interfaces, OpenCL/HIP/ROCm runtime.
- SVM/page migration, peer-to-peer and multi-GPU/XGMI.
- SR-IOV/VF support and virtualized TMR discovery. The current Haiku TMR snapshot explicitly uses the non-VF path.
- RAS telemetry, advanced profiling/performance counters, secure execution and enterprise management APIs.

## Existing Haiku foundations that can be retained

The branch already contains useful portable or partially integrated components:

- PCI ID classification and BAR5 resource validation.
- PCI lease and owner-lifecycle handling, explicit acquire/release, state query and read-only TMR snapshot.
- PSP firmware container validation and bounded kernel-owned staging; no firmware boot is yet connected to the probe ioctl.
- IP Discovery parsing, TMR resolution/acquisition abstractions, MM_INDEX VRAM access and firmware-reserved system-memory validation.
- DCN401 register-offset normalization and AUX0–AUX3 MMIO transaction layer.
- DP 2.1b capability parsing, native AUX/I2C-over-AUX, E-EDID acquisition, EDID/CTA parsing and mode filtering.
- HDMI Forum capability parsing, SCDC helpers, FRL selection and a bounded FRL training coordinator.
- CPU 2D renderer and Haiku accelerant-hook adapters.

These pieces reduce the amount of protocol and validation work remaining, but they are not substitutes for PSP/SMU/GMC/interrupt/scheduler/DMUB/PHY integration or a real Haiku accelerant.

## Reference sources

- AMDGPU installer / stack-variant overview: https://amdgpu-install.readthedocs.io/en/amd-18.30/install-overview.html
- AMD Software: PRO Edition 25.Q3 release notes: https://www.amd.com/en/resources/support-articles/release-notes/amd-software--pro-edition-25-q3-for-linux-release-notes.html
- Radeon Software for Linux 25.20.3 release notes: https://www.amd.com/en/resources/support-articles/release-notes/RN-AMDGPU-UNIFIED-LINUX-25-20-3.html
- AMD Linux driver downloads and current product-family coverage: https://www.amd.com/en/support/download/linux-drivers.html
- Upstream Linux AMDGPU PCI matching and kernel driver: https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_drv.c
- pciutils current PCI ID database: https://github.com/pciutils/pciids/blob/master/pci.ids
- Haiku PCI table: `src/add-ons/accelerants/amdgpu_rdna4/kernel/pci_ids.cpp`
- Haiku kernel probe/lease driver: `src/add-ons/kernel/drivers/graphics/amdgpu_rdna4/driver.cpp`

## Validation status

The allowlist correction has host-side regression assertions in `tests/pci_ids_test.cpp`. The branch must still pass the complete portable RDNA4 suite and kernel add-on syntax check after this commit. A full Haiku kernel/bootloader build and physical Navi48 validation remain separate acceptance gates.


## Follow-up source audit: PSP selector and staging integration

Reviewed the branch's PSP selector, firmware handoff, persistent device owner,
probe ioctl and PSP boot-firmware builder after the initial feature/PCI audit.

### Firmware selector behavior confirmed

- `SelectPspV14FirmwareNames()` accepts only PSP IP 14.0 and MP0 revisions 2
  and 3. It selects exact SOS/TA filenames for each revision and separately
  selects standard versus kicker names. It does not fall back across revisions
  or variants.
- `AcquirePspV14FirmwareBundle()` uses those exact names through an injected
  provider, validates SOS and TA container structures, requires release tokens,
  and releases partial acquisitions on failure.
- The selector tests cover both 14.0.2 and 14.0.3 standard/kicker names and
  reject 14.0.4 and non-14.x IP versions. This proves the selector's current
  policy, but does not independently prove that every Navi48 board reports one
  of those MP0 revisions or that the chosen firmware files are present in a
  particular Haiku firmware package.
- `BuildPspV14BootFirmware()` resolves the SOS component layout and supports
  the primary/auxiliary package variants implemented by the parser. It still
  does not perform PSP hardware I/O.

### Integration gaps and security boundary

The kernel probe driver's `RDNA4_IOCTL_SET_PSP_FIRMWARE` currently copies and
structurally validates a flat SOS/TA handoff, then stores it in the probe
record. The inspected `DeviceIoctl()` path does not call
`HaikuRdna4Device::AdoptStagedPspFirmware()`, `AcquirePspFirmware()`,
`AcquireDiscoveryTable()`, or a PSP boot transaction. The persistent owner
APIs and probe staging buffer therefore remain disconnected: staging is not
adoption, and adoption is not boot.

The staged handoff's `kickerFirmware` bit is supplied by the caller. The owner
uses that bit to choose an expected selector branch, but the handoff carries no
firmware filename, package identity, cryptographic digest, or authenticated
variant metadata. Structural validation plus a caller-asserted bit cannot
prove that the SOS and TA blobs are the exact selected standard/kicker files.
The source comments correctly acknowledge this limitation. Do not use the
staged handoff as the production PSP firmware source or enable PSP boot from
it until identity/provenance is bound to a trusted kernel-side firmware
provider or an independently verified manifest/digest policy.

The preferred production path is the injected kernel-side
`PspV14FirmwareProvider`: derive the MP0 version from validated IP Discovery,
select exact filenames in kernel policy, load both blobs through a trusted
provider, validate them, retain provider ownership, build the boot component
set, and only then permit a separately reviewed PSP boot transaction. If a
userspace staging path is retained for development, it must be explicitly
non-bootable unless its variant and content identity are authenticated.

### Next implementation gates

1. Add a Haiku-native firmware provider with explicit ownership/lifetime and
   deterministic lookup under the system firmware directory. Do not invent a
   kernel firmware API; verify the available Haiku module/API and locking rules
   first.
2. Connect validated IP Discovery to the persistent device owner under the
   driver's existing serialization lock. Keep ACPI TMR provenance validation
   in front of discovery acquisition.
3. Acquire firmware using the exact discovered MP0 revision and kernel-selected
   standard variant. Initially reject kicker firmware until its need and
   provenance are established for the target board.
4. Add a single transaction coordinator that owns firmware bundle, DMA staging,
   PSP mailbox, timeout/retry and rollback state. It must leave the owner
   retryable on partial failure and must not enable bus mastering until DMA
   mappings and teardown are proven safe.
5. Add host tests for selector-to-provider path binding, missing SOS/TA files,
   wrong-revision containers, partial provider failures, bundle release order,
   unsupported kicker variants, and failed boot rollback. Then run the
   portable suite and Haiku kernel build before any hardware activation.

No PSP boot or Navi48 hardware validation is claimed by this source audit.


## Follow-up: Haiku kernel firmware-loading API audit

Inspected the branch's Haiku kernel module and VFS interfaces before choosing
an implementation for the injected `PspV14FirmwareProvider`.

### What Haiku exposes

- `headers/private/kernel/kmodule.h` exposes `get_module()`,
  `put_module()`, `load_module()`, `unload_module()` and module path lookup.
  These APIs load kernel add-on images and exported `module_info` objects;
  they are not a generic firmware-blob loader and must not be used to load
  PSP .bin files as if they were kernel modules.
- `src/system/kernel/module.cpp` confirms module search paths are under
  system/user add-on directories and the module manager owns module image
  lifetime/reference counts. This is separate from firmware data storage.
- `headers/private/kernel/vfs.h` exposes private kernel VFS primitives,
  including `vfs_get_vnode_from_path()`, `vfs_open_vnode()`,
  `vfs_get_cookie_from_fd()` and `vfs_synchronous_io()`. These indicate a
  possible in-kernel file-read route, but they are low-level VFS interfaces,
  not a ready-made firmware provider. The driver still needs a verified
  open/read/close sequence, correct I/O request initialization, path policy,
  file-size bounds, and vnode/fd lifetime handling. Do not call userland
  `BFile`/Storage Kit APIs from a kernel driver.
- The bootloader has its own VFS and file abstractions, but those operate in
  the pre-kernel loader environment and are not reusable by a running kernel
  add-on.
- Haiku's public firmware repository is currently a collection of firmware
  images (including U-Boot and selected Wi-Fi firmware), not evidence of a
  generic kernel firmware-loading API or a packaged AMD PSP 14.x firmware set.

### Implementation decision

Do not invent a `load_firmware()` kernel API or add a new generic firmware
subsystem just for this driver. Keep the already-defined
`PspV14FirmwareProvider` as the narrow seam. The next safe implementation
should be a driver-private provider backed by the kernel VFS only after its
exact I/O contract is verified against the matching Haiku headers and an
existing in-kernel caller. It must:

1. Resolve only fixed selector-generated relative names beneath a dedicated
   system firmware directory; reject absolute paths, traversal components,
   symlinks escaping the root, and user-writable firmware directories.
2. Open read-only, verify a regular file and a bounded exact size before
   allocation; cap each PSP blob to the established handoff maximum and reject
   short reads, long files, and arithmetic overflow.
3. Keep immutable kernel-owned buffers and a provider token until the device
   owner releases the firmware bundle. Release must be safe on every partial
   load path and after failed initialization.
4. Select names exclusively from validated MP0 IP Discovery. Production boot
   should initially permit only the standard pair; kicker support remains
   disabled until the exact board requirement and firmware provenance are
   demonstrated.
5. Never accept the firmware path or variant from the ioctl caller. The
   existing caller-supplied staged handoff remains diagnostic/development-only
   and must not authorize hardware boot.

### Why no provider implementation was added in this step

The current source confirms the available low-level VFS entry points but the
review has not yet verified a complete in-kernel read implementation, the
lifetime contract for an opened vnode/fd, or an existing driver-side example
that can be followed safely. Adding a guessed read loop or calling an
unverified private interface in a kernel driver would create a new kernel
crash/security risk. The next code change must first trace these VFS APIs to
an established in-kernel caller and test exact short-read/error/cleanup
semantics. This is a deliberate fail-closed boundary, not a completed firmware
provider.

### Source references inspected

- `headers/private/kernel/kmodule.h`
- `src/system/kernel/module.cpp`
- `headers/private/kernel/vfs.h`
- `src/system/boot/loader/vfs.cpp` (bootloader-only VFS; not a kernel driver API)
- `src/add-ons/accelerants/amdgpu_rdna4/kernel/psp_firmware.h`
- `src/add-ons/accelerants/amdgpu_rdna4/kernel/psp_firmware.cpp`
- `src/add-ons/accelerants/amdgpu_rdna4/kernel/haiku_rdna4_device.cpp`
- `src/add-ons/kernel/drivers/graphics/amdgpu_rdna4/driver.cpp`

No PSP boot or physical Navi48 validation is claimed.


### Follow-up source audit: kernel file-read path and IORequest contract

The next pass traced the concrete request implementation and the kernel
file-descriptor read path. This narrows the implementation choice, but it does
not yet establish that every required symbol is linkable from a loadable
graphics driver.

#### IORequest findings

- The concrete `IORequest` class is implemented in
  `src/system/kernel/device_manager/IORequest.h/.cpp`. Its `Create()`
  allocates a request; `Init()` allocates an `IOBuffer`, copies the vector
  descriptors, records the current thread/team and initializes request state.
- `vfs_synchronous_io()` is implemented in
  `src/system/kernel/fs/vfs_request_io.cpp`. It consumes an initialized
  `io_request`, iterates its virtual vectors and invokes a synchronous
  callback. The request must be completed with `SetStatusAndNotify()`;
  `Wait()` is the request's completion wait primitive.
- The public driver header
  `headers/os/drivers/io_requests.h` only forward-declares `io_request`
  and exposes helpers for inspecting and completing requests supplied to a
  driver (for example `read_from_io_request()` and
  `notify_io_request()`). It does not expose `IORequest::Create()` or
  `Init()`. Constructing an arbitrary VFS read request from a graphics
  add-on would therefore depend on kernel-internal C++ implementation details,
  not the documented driver request interface.
- The existing VFS page-I/O helpers create and initialize `IORequest`
  internally, then dispatch it to a vnode. They are page-cache/device paths,
  not a simple exported firmware-file loader.

#### Kernel file-descriptor route discovered

The source does contain a simpler candidate route that avoids constructing an
`IORequest`:

1. `vfs_get_vnode_from_path(path, true, &vnode)` resolves a path in the
   kernel VFS context and returns a referenced vnode.
2. `vfs_stat_vnode(vnode, &stat)` can inspect the vnode before opening it.
3. `vfs_open_vnode(vnode, O_RDONLY, true)` opens it in the kernel I/O context
   and returns a kernel file descriptor.
4. `_kern_read(fd, offset, kernelBuffer, length)` is implemented in
   `src/system/kernel/fs/fd.cpp`. Unlike `_user_read()`, it obtains the
   descriptor from `get_current_io_context(true)` and passes the supplied
   buffer directly to the file descriptor's read operation. It reports the
   number of bytes read, so the provider must loop or reject any short read.
5. `_kern_close(fd)` closes the descriptor in the kernel I/O context, and
   `vfs_put_vnode(vnode)` releases the vnode reference acquired by the path
   lookup.

This is a more plausible synchronous read sequence than hand-constructing an
internal `IORequest`. It also gives explicit fixed-offset reads and permits
regular-file/size checks before allocation. The descriptor must be closed on
every path, including stat, open, allocation, read and validation failures;
the vnode reference must likewise be released exactly once.

#### Remaining blockers before implementing the provider

- The functions above are private kernel VFS/syscall interfaces. The
  inspected public `headers/os/drivers/KernelExport.h` does not declare
  them. `headers/build/private/kernel/syscalls.h` declares
  `_kern_read()`/`_kern_close()`, but it is a build/private header and its
  macros remap symbols for the kernel build. A header declaration alone does
  not prove that the runtime loader exports the required symbols to a kernel
  add-on. The kernel module export/relocation path and actual export set must
  be verified before relying on these calls.
- Confirm the exact kernel-add-on include and link contract for
  `vfs_get_vnode_from_path()`, `vfs_stat_vnode()`,
  `vfs_open_vnode()`, `vfs_put_vnode()`, `_kern_read()` and
  `_kern_close()`. If they are not exported, do not force-link private
  kernel internals; add a narrow, reviewed kernel firmware-file service or
  another supported interface instead.
- A fixed absolute path alone does not prove containment if path traversal
  follows symlinks. The firmware directory's ownership/permissions, symlink
  policy and package installation location must be verified. The provider
  must reject non-regular files, zero/oversized files, integer overflow,
  short reads and any file whose final size differs from the expected
  container length.
- `vfs_get_cookie_from_fd()` is not needed for the candidate descriptor
  route; it is a low-level helper and must not be mistaken for a read API.
- No existing in-kernel graphics-driver consumer of this complete
  open/read/close sequence has yet been verified. The source trace establishes
  the behavior of the kernel implementation, not a supported module ABI.

#### Decision

Do not add a provider or call these private functions from the driver until
the module export/relocation path is verified. Prefer the kernel-context
file-descriptor route over direct `IORequest` construction if the exact
symbols are exported and the path/permission policy can be enforced. If they
are not exported, the right next change is a narrow kernel-owned firmware
loading interface with bounded reads and explicit buffer ownership—not a
driver-local dependency on unexported kernel internals.

No firmware provider, PSP boot, full kernel build or physical Navi48 validation
is claimed by this audit.


### Follow-up: kernel add-on symbol resolution verified at source level

The previous blocker about runtime symbol resolution is now narrower. The
branch's kernel build and ELF loader show that kernel add-ons are relocated
against the kernel image:

- `src/system/kernel/Jamfile` links the kernel with
  `-export-dynamic`.
- `src/system/kernel/kernel_versions` defines `KERNEL_BASE` with
  `global: *;`, so the version script does not restrict the kernel's global
  symbols to the public `KernelExport.h` declarations.
- `src/system/kernel/elf.cpp` resolves a non-local add-on relocation against
  the kernel image first (unless the add-on is marked symbolic), using
  `elf_find_symbol()`. The kernel add-on load path uses this relocation
  machinery.
- `_kern_open()`, `_kern_read()`, and `_kern_close()` are non-static
  kernel functions. The kernel ELF loader itself demonstrates the intended
  kernel-context pattern: `_kern_open(-1, path, O_RDONLY, 0)`, then
  `_kern_read(fd, offset, kernelBuffer, length)`, followed by cleanup.
- The RDNA4 driver's Jamfile already uses `UsePrivateKernelHeaders`, which
  supplies the private kernel header search path used by kernel add-ons.

This source-level evidence makes the kernel file-descriptor route materially
more credible than the previous audit allowed. It does not replace a real
kernel add-on link/build: the next implementation must verify the actual
headers selected by the build, ensure the required declarations are available
without accidentally importing the build-only syscall remapping header, and
confirm the resulting add-on has no unresolved symbols.

The preferred implementation is now the smallest possible kernel-context
file reader using the same `_kern_open`/`_kern_read`/`_kern_close`
pattern used by the ELF loader. The extra vnode lookup/open path is not needed
for this reader. Keep path selection fixed in kernel policy, stat the opened
file, require a regular file and a bounded exact size, loop until every byte
is read, reject early EOF, and use scoped cleanup for the fd and buffer.
Do not use `vfs_synchronous_io()` or construct `IORequest` objects.

Still unresolved before production use: exact installed firmware directory
ownership and symlink policy, confirmation that the standard PSP 14.0.2/14.0.3
SOS/TA pair is actually packaged for the target board, and a real kernel
add-on build/link. No PSP boot or physical Navi48 validation is claimed.


### Implemented: bounded kernel-context PSP firmware provider

The RDNA4 branch now contains a first kernel-context firmware provider:

- `haiku_psp_firmware_provider.cpp/.h` implements
  `CreateHaikuPspV14FirmwareProvider()`, matching the existing injected
  `PspV14FirmwareProvider` interface.
- The provider accepts only the four standard selector paths for PSP
  14.0.2/14.0.3 SOS and TA. Kicker variants, absolute paths, traversal,
  unsupported revisions and arbitrary caller-supplied paths are rejected.
- The proposed package location is
  `/boot/system/data/firmware/amdgpu/`. It opens the firmware root, the
  `amdgpu` subdirectory and the final file as separate descriptors, using
  `O_DIRECTORY` and `O_NOFOLLOW` where applicable.
- Both directories must be root-owned directories and not group/world
  writable. The firmware must be a root-owned regular file, not group/world
  writable, non-empty and no larger than 32 MiB.
- The provider reads into a kernel-owned allocation with an exact bounded
  loop, rejects short/failed reads, rechecks file identity and size, and
  returns the allocation as its ownership token. Release frees the token.
- `HaikuRdna4Device::AcquirePspFirmwareFromSystem()` now connects this
  provider to the existing validated MP0 revision selector and requests
  standard firmware only. Kicker images remain disabled.

#### Validation and remaining integration boundary

The GitHub Actions run for branch head
`3a4c3cf74c05a5fffa9fcd2471a948286ffd3e58` completed successfully:
- PSP 14 firmware container validation tests passed, including the new
  standard-path allowlist checks.
- The Haiku RDNA4 kernel add-on syntax-check step passed, which compiles the
  provider source in the add-on build context.

This is not a complete Haiku kernel build or a runtime filesystem test. The
`/boot/system/data/firmware/amdgpu/` package/install convention is proposed
by this provider; the branch does not yet install the AMD PSP blobs or prove
that all supported Navi48 boards use PSP MP0 revision 14.0.2 or 14.0.3.
Directory/file ownership and no-follow behavior still need validation on a
real Haiku system. The provider is available through the device-owner API,
but the current probe driver's ioctl path does not yet acquire IP Discovery
and call `AcquirePspFirmwareFromSystem()`. The legacy staged ioctl remains
separate and is not adopted for PSP boot.

No PSP boot, GPU reset, hardware activation, or physical Navi48 validation
is claimed.


The reader was hardened further after the initial provider implementation:
it now opens `/boot`, `system`, `data`, `firmware`, and `amdgpu` as
separate directory descriptors, applying no-follow, directory-type,
root-ownership and non-group/world-writable checks at each step before
opening the leaf firmware file. This avoids relying on a single multi-component
path lookup for the trusted firmware subtree.

The directory convention remains a proposed package target, not an assertion
that the directory or PSP blobs are currently installed. The latest
hardening commit is being checked by the branch workflow; the prior head
`3a4c3cf74c05a5fffa9fcd2471a948286ffd3e58` passed the portable firmware tests
and kernel add-on syntax-check step.


### Connected: privileged IP Discovery and standard PSP firmware ioctls

The kernel probe driver's control path now reaches the provider through explicit
root-only operations. The device ABI minor version is 4.

- `RDNA4_IOCTL_ACQUIRE_DISCOVERY` requires the existing explicit PCI acquire.
  It reads the DCN401 TMR snapshot, initializes the per-device VRAM reservation
  allocator from the reported VRAM size, and calls the owner's validated
  `AcquireDiscoveryTable()` path with the optional PCI-matched XCC ACPI TMR
  metadata. The 10 KiB table buffer is temporary; parsed IP Discovery records
  are retained in the per-device probe record.
- `RDNA4_IOCTL_LOAD_PSP_FIRMWARE` accepts a versioned request containing
  only the die ID and MP0 instance. It rejects unknown request flags and
  non-zero reserved fields, then resolves that MP0 from the already validated
  IP Discovery table and loads the standard PSP SOS/TA pair from the kernel
  firmware provider. It does not accept a filename or firmware variant.
- The hardware-state ABI now reports discovery readiness and whether the PSP
  firmware bundle is loaded.
- `RDNA4_IOCTL_RELEASE_PCI` shuts down the owner first, and only after
  successful cleanup releases the external VRAM reservation object and
  retained discovery metadata.

The sequence remains explicit: privileged caller acquires PCI, acquires
Discovery, optionally loads the selected PSP firmware pair, and later releases
the device. Firmware loading is not PSP boot. The existing userspace staged
firmware ioctl is still separate and is not adopted by this path.

The workflow for the driver integration commit
`f6acbea167e5bf1c4dae72901e6c2bb8c2bf297b` passed the versioned ABI tests,
PSP firmware container tests and kernel add-on syntax check. A subsequent
small hardening change also rejects non-zero PSP request flags; its own
workflow result is pending at the time of this documentation update.

Outstanding validation: actual Haiku kernel/add-on link and boot, existence
and package ownership of `/boot/system/data/firmware/amdgpu/`, availability
and licensing of the exact PSP blobs, Navi48 MP0 revision/instance discovery
on real boards, and real hardware read/cleanup behavior. No PSP boot, bus
master enablement, GPU reset, or display modeset is performed by these ioctls.


The follow-up request-flag hardening commit
`49b1cb32128569dba326c185e9f5460eef8dc39d` also passed the complete
`RDNA4 portable display tests` workflow, including the versioned ABI test,
PSP firmware container test, and kernel add-on syntax-check step.


### Firmware provenance and redistribution audit

The current Haiku firmware repository was checked before choosing a package
source. Its published contents are U-Boot and Wi-Fi firmware; it does not
currently contain an AMDGPU firmware subtree. Its README requires firmware
binaries to have documented source locations and says licenses are followed
strictly.

The upstream Linux firmware `WHENCE` manifest currently lists the exact
standard PSP pairs used by this provider:
- PSP 14.0.2: `psp_14_0_2_sos.bin` and `psp_14_0_2_ta.bin`.
- PSP 14.0.3: `psp_14_0_3_sos.bin` and `psp_14_0_3_ta.bin`.
It also lists 14.0.3 kicker SOS/TA files, which this provider intentionally
does not accept. An upstream firmware commit dated 2026-10-16 updated the
14.0.2 TA blob; this is evidence of ongoing blob maintenance, not a pinned
Haiku package release.

The AMDGPU section of `WHENCE` marks these blobs redistributable under
`LICENSE.amdgpu`. That license allows binary redistribution subject to
conditions including retaining the copyright/permission/disclaimer notices,
prohibiting reverse engineering, decompilation and disassembly, and complying
with applicable export laws. Any Haiku firmware package must therefore ship
the exact license text and provenance metadata alongside the unmodified
binaries. The current Haiku firmware repository's README policy is consistent
with requiring this review before adding blobs.

Decision: do not copy firmware binaries into the Haiku kernel repository or
claim that the proposed system firmware directory is populated. The next
packaging step should create/review a separate firmware package (or a
reviewed addition to the Haiku firmware repository) that installs the four
standard files under `/boot/system/data/firmware/amdgpu/`, includes
`LICENSE.amdgpu` and a pinned `WHENCE`/source commit record, preserves the
binaries byte-for-byte, and passes package ownership/permission checks.
Until then, the provider safely returns unavailable when files are absent.

Sources reviewed:
- Haiku firmware repository README and current top-level contents.
- Linux firmware `WHENCE` entries for PSP 14.0.2/14.0.3 and the AMDGPU
  redistributable license declaration.
- Upstream PSP 14.0.2 firmware update commit
  `ff4209304cec50d7790e5a288360b0cb635d1f3c`.


### PSP firmware package manifest pinned

Added `docs/rdna4/psp-firmware-package-manifest.md` as the package staging
specification. The source baseline is now pinned to
`kernel-firmware/linux-firmware` commit
`cc116cc451f80e2e86847a67bcf0a8a26a96b4c0`. Its `WHENCE` lists all four
standard PSP 14.0.2/14.0.3 SOS and TA images, and the AMDGPU section declares
them redistributable under `LICENSE.amdgpu`. The same snapshot also lists
DCN 4.0.1 DMCUB, but that image is intentionally outside this PSP-only
package.

The package manifest defines the four exact source/target paths, excludes all
kicker variants, fixes the installation path to
`/boot/system/data/firmware/amdgpu/`, and specifies root ownership,
non-group/world-writable permissions, regular-file-only installation and
atomic publication. It also defines negative package tests for missing pair
members, tampered content, symlinks, unsafe permissions and partial upgrades.

**Release blocker retained intentionally:** this source-only repository pass
did not download the four binary objects, so no byte lengths, Git blob IDs or
SHA-256 digests are asserted. Those values must be generated from the actual
objects at the pinned commit and reviewed before a package can be published.
The manifest is therefore a pinned source specification, not an installable
binary package or proof that the files are present on a Haiku system.

The next gate is to build the package lock data from the four pinned binary
objects, include the exact `LICENSE.amdgpu` and pinned `WHENCE`, then run
package install/verification tests on Haiku. PSP boot remains a separate
future milestone; this package work does not enable bus mastering, GPU reset
or display modesetting.


### PSP package tooling added

Added a source-pinned package builder at
`src/add-ons/accelerants/amdgpu_rdna4/tools/package_psp_firmware.py`.
It requires the exact upstream commit, extracts the four standard PSP blobs
directly from Git objects, computes Git blob IDs, sizes and SHA-256 digests,
copies the pinned WHENCE and full AMDGPU license text, and stages the payload
under the same directory layout checked by the kernel provider. The builder
detects either the legacy root-level license path or the newer
`LICENSES/LICENSE.amdgpu` location in the pinned source tree; it never
substitutes a license from a different revision.

A package verifier now rejects missing or extra firmware entries, symlinks,
unsafe write permissions, and digest/size mismatches. Unit tests cover those
negative cases and are wired into `RDNA4 portable display tests`.

The generated lock is intentionally created from the checked-out pinned Git
objects at package-build time rather than populated with guessed values.
The build script and test workflow are committed, but the current GitHub
connector query did not return a workflow run/status for the latest commit.
Therefore these tests are **added but not yet confirmed passing**. The package
staging tree is also not yet a Haiku package-manager archive; package recipe,
root-owned installation test, and real Haiku filesystem/provider validation
remain open.
