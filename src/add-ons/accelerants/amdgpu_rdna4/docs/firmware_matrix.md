# RDNA4 firmware family matrix

This matrix records the upstream Linux firmware families used to plan the
Haiku Navi 44/Navi 48 bring-up. It is a request-name and compatibility guide,
not a substitute for IP Discovery or a board-specific hardware qualification.

## Firmware selection must follow discovered IP versions

Do not select firmware from the marketing name or PCI ID alone. After the
device is safely identified, use the discovered IP versions for MP0/PSP,
GC, SDMA, SMU, DCN and VCN. Reject an incomplete or mixed firmware set before
starting PSP or any other IP block. Never silently fall back to a different
generation's image.

| ASIC / display family | PCI IDs in this project | GC | PSP / MP0 | SMU | SDMA | Display IP |
|---|---|---|---|---|---|---|
| Navi 44 | 1002:7590 (probe-only) | 12.0.0 / gfx1200 | 14.0.2 | 14.0.2 | 7.0.0 | DCN 4.0.1 |
| Navi 48 | 1002:7550 (display candidate) | 12.0.1 / gfx1201 | 14.0.3 | 14.0.3 | 7.0.1 | DCN 4.0.1 |
| Navi 48 Pro | 1002:7551 (probe-only pending board validation) | 12.0.1 / gfx1201 family; verify discovery | 14.0.3 family; verify discovery | 14.0.3 family; verify discovery | 7.0.1 family; verify discovery | DCN 4.0.1 family; verify discovery |

## Expected Linux firmware names

The following are upstream Linux firmware request families. The driver should
request only the components required by the discovered IP versions and the
features it actually enables.

### Navi 44 / gfx1200

- PSP: `psp_14_0_2_sos.bin`, `psp_14_0_2_ta.bin`
- GC: `gc_12_0_0_imu.bin`, `gc_12_0_0_me.bin`,
  `gc_12_0_0_mec.bin`, `gc_12_0_0_pfp.bin`,
  `gc_12_0_0_rlc.bin`, `gc_12_0_0_uni_mes.bin`
- SDMA: `sdma_7_0_0.bin`
- SMU: `smu_14_0_2.bin`
- Display microcontroller: `dcn_4_0_1_dmcub.bin`
- VCN: `vcn_5_0_0.bin`

### Navi 48 / gfx1201

- PSP: `psp_14_0_3_sos.bin`, `psp_14_0_3_ta.bin`; the current firmware archive also lists `psp_14_0_3_sos_kicker.bin` and `psp_14_0_3_ta_kicker.bin` as distinct variants. Do not substitute kicker images for the base files without matching the Linux boot path and firmware header.
- GC: `gc_12_0_1_imu.bin`, `gc_12_0_1_me.bin`,
  `gc_12_0_1_mec.bin`, `gc_12_0_1_pfp.bin`,
  `gc_12_0_1_rlc.bin`, `gc_12_0_1_uni_mes.bin`
- SDMA: `sdma_7_0_1.bin`
- SMU: `smu_14_0_3.bin`
- Display microcontroller: `dcn_4_0_1_dmcub.bin`
- VCN: `vcn_5_0_0.bin`

The firmware request list can vary with kernel revision, feature selection,
and whether PSP or host-assisted loading is used. Confirm the exact active
request sites and file list against the matching upstream Linux source revision
before implementing the loader. Do not infer that every listed image must be
loaded in every boot path.

## Firmware loader requirements for Haiku

1. Identify IP versions from the validated IP Discovery table, not PCI marketing
   labels alone.
2. Validate the AMD common header, exact declared file size, header version,
   discovered IP major/minor, payload bounds, and every selected component
   descriptor before allocating or submitting it. Linux's common firmware
   validator currently checks the declared size against the blob size; do not
   claim the header CRC field is verified unless a matching CRC algorithm and
   covered byte range are independently confirmed.
3. Keep PSP secure-OS (SOS) boot, PSP trusted application (TA), and subsequent
   IP firmware loads as separate, versioned phases. Do not assume the PSP 13.x
   boot sequence applies to RDNA4; these RDNA4 families use PSP 14.x.
4. Model the PSP 14.x bootloader stages separately from TA initialization.
   The current upstream Linux PSP 14.0.2/14.0.3 hardware-start path loads optional
   KDB, SPL, SYS_DRV, SoC driver, interface driver, HADDRV (the former debug
   driver), RAS driver and IP-key-manager driver, then SOS. Do not add an SPDM
   bootloader stage unless a matching upstream PSP 14.x path explicitly does so. Each optional
   component is skipped if its descriptor is absent. Only after that sequence
   does Linux create the PSP KM ring and continue TMR setup. Do not collapse
   this into a guessed SOS-then-TA sequence.
5. Keep firmware buffers and command memory alive until PSP completion/fence
   confirms consumption. Bound every wait and return a recoverable error.
6. Do not enable bus mastering or issue DMA until DMA-visible memory,
   addressability, cache coherency, and IOMMU behavior are established.
7. Treat any PSP timeout, malformed response, or partial firmware load as a
   failed device initialization. Quiesce/reset only through a verified,
   generation-correct path.
8. Do not bundle binary firmware in this repository. Distribute firmware
   separately under the applicable linux-firmware / AMD redistribution terms;
   preserve provenance and license metadata for every image.

## PSP 14.0.x bootloader protocol notes

The current upstream Linux PSP 14 implementation uses MP0 mailbox registers
C2PMSG_35, C2PMSG_36 and C2PMSG_81 for the bootloader path. The bootloader-ready
poll checks bit 31 of C2PMSG_35. For ordinary component loads, Linux copies the
selected component to its PSP firmware staging buffer, writes the staging
address in 1 MiB units to C2PMSG_36, writes the bootloader command to
C2PMSG_35, and waits for the bootloader-ready indication again. SOS has a
separate path: it submits LOAD_SOSDRV and waits for C2PMSG_81 to change after
the mailbox handshake. Linux treats a nonzero C2PMSG_81 as the sOS sign of
life. These are reference semantics, not yet a Haiku hardware implementation.

### MP0 / MPASP register-index cross-check

The matching Linux register-definition header is
`drivers/gpu/drm/amd/include/asic_reg/mp/mp_14_0_2_offset.h`. It defines the
following MPASP register indices for the PSP 14.0.2/14.0.3 path used by
`psp_v14_0.c`:

| Register | Register index | BASE_IDX |
|---|---:|---:|
| `MPASP_SMN_C2PMSG_35` | `0x0063` | `0` |
| `MPASP_SMN_C2PMSG_36` | `0x0064` | `0` |
| `MPASP_SMN_C2PMSG_81` | `0x0091` | `0` |

Linux maps the MP0 logical IP block to IP Discovery hardware ID `255`
(`MP0_HWID`) and computes a register address using
`SOC15_REG_OFFSET(MP0, instance, reg)`:
`adev->reg_offset[MP0_HWIP][instance][BASE_IDX] + reg`. For this header,
`BASE_IDX` is zero. Therefore the table above supplies only the register's
in-block dword index; the MP0 instance base must also be resolved from the
active ASIC's initialized register-base data. The Haiku IP Discovery layer now also resolves MP0 (hardware ID 255) and
normalizes its first base-address entry using the same low-30-bit rule for
64-bit discovery addresses as Linux. `BuildMp0RegisterBaseOffset()` provides
the dword base, and `GetPspV14MailboxRegisterByteOffset()` combines it with
the three PSP register indices, multiplies by four, and bounds-checks the
result against the mapped BAR size. These are portable address-calculation
helpers only; they do not read or write MMIO. A real PSP transport still
requires the verified hardware mapping, access ordering, and read-only
hardware validation before any mailbox writes can be enabled.

These values are generated SOC15 register indices, **not PCI BAR byte
offsets** and must not be added directly to a mapped BAR pointer. Linux accesses
them through `SOC15_REG_OFFSET(MP0, 0, ...)` and the MP0 register accessors.
Linux AMDGPU maps PCI BAR5 as its register-MMIO aperture for Bonaire and
newer ASICs; its source selects `pci_resource_start(..., 5)` and
`pci_resource_len(..., 5)` for `rmmio_base/rmmio_size`, then accesses
SOC15 registers through that mapping. The Haiku branch's BAR5 selection is
therefore consistent with the established AMDGPU register-BAR convention.
This does **not** make the MPASP indices above direct byte offsets: the
Haiku transport still needs to reproduce the MP0/SOC15 register-index
translation, access width, ordering, and any required indexed/indirect
register semantics, then verify the result against Navi 48 hardware. A
read-only MMIO reader now combines the discovered MP0 base with these checked
byte offsets and performs bounded BAR-range validation before volatile reads.
It is not yet integrated into the live device lifecycle and has only been
tested against a synthetic BAR buffer, not physical Navi 48 hardware. It
deliberately exposes no mailbox write callback.

The BAR5 mapping choice is corroborated by upstream Linux
`amdgpu_device.c`, which maps BAR5 for register MMIO on Bonaire and newer
ASICs. This is distinct from the VRAM aperture and doorbell BARs; do not
conflate the three resources when building the Haiku device context.

`HaikuRdna4Device::ReadPspMailboxSnapshot()` now composes the acquired
IP Discovery information, the MP0 base resolver, the BAR5 mapping, and this
read-only transport. It refuses to run before the discovery table has been
acquired and never enables bus mastering, writes C2PMSG, or loads firmware.
The probe-only driver does not call this method automatically.

The MP0 base resolver and PSP mailbox byte-offset calculator are covered
by portable tests for 32-bit and 64-bit discovery base normalization,
missing MP0 instances, empty base arrays, overflow, invalid register IDs,
and BAR bounds. The test suite intentionally stops at address calculation;
it does not perform a volatile MMIO read or write.

The current `psp_platform.*` layer exposes that read-only snapshot: it reads
C2PMSG_35 and C2PMSG_81, derives the ready and secure-OS-alive flags, and
leaves the caller's output unchanged if either read fails. The adapter tests
also verify that the snapshot path performs no writes. This is useful for
bring-up diagnostics only; it does not establish that a real hardware register
transport is present.

The TA v1.0 parser now has a component-specific resolver for its legacy
XGMI, RAS, HDCP, DTM and Secure Display descriptors. It follows Linux's
layout: XGMI and HDCP begin at the common ucode-array base; RAS is relative
to the XGMI base; DTM and Secure Display are relative to the HDCP base.
For this v1.0 package those two bases resolve to the same ucode-array start,
but the resolver keeps the component relationships explicit and checks every
final range. Empty optional descriptors are accepted only when both offset
and size are zero. The returned views borrow the original firmware blob.

The validator also supports TA v2.0 packed descriptors (16-byte entries:
firmware type, version, payload-relative offset and size), enforcing the Linux
packaging-count ceiling, header/table bounds, payload ranges and unique known
types. It returns typed borrowed component views and leaves unknown type IDs
identifiable for forward-compatible handling.

The strict `SelectPspV14FirmwareNames()` helper now chooses the matching
14.0.2 or 14.0.3 SOS/TA filenames from the discovered MP0 major/minor/revision
and kicker mode. It deliberately rejects unsupported IP revisions and does
not fall back between standard and kicker packages. This matches the current
linux-firmware manifest: 14.0.2 has standard SOS/TA files, while 14.0.3 has
both standard and kicker SOS/TA variants.

A callback-based `AcquirePspV14FirmwareBundle()` now requests the selected
SOS and TA files as a matched pair, validates the SOS container and TA v1/v2
container, and releases both provider tokens on every failure path. The
`HaikuRdna4Device::AcquirePspFirmware()` now obtains the MP0
major/minor/revision from the supplied IP Discovery record, requests the
exact firmware pair through this provider API, and retains the bundle until
device `Shutdown()`. It is an explicit caller action; the probe path does not
invoke it automatically, and this method does not stage firmware to PSP.

caller-owned bundle is zero-initialized, retains both provider tokens until
`ReleasePspV14FirmwareBundle()`, and is covered by fake-provider tests for
successful acquisition, partial-load failure, malformed TA cleanup and
double-acquire rejection. `HaikuRdna4Device::AcquirePspFirmware()` obtains the MP0
major/minor/revision from the supplied IP Discovery record and stores the
validated bundle in the device object. `PspFirmwareBundle()` exposes a
read-only pointer to later boot stages; `Shutdown()` releases the provider
tokens. The provider context and callback code must remain alive until
Shutdown. Acquisition is an explicit caller action and is not invoked by the
probe driver.

This is a provider abstraction only: the branch
does not yet contain a concrete Haiku filesystem firmware provider.

This does not authenticate signatures or stage/load/invoke a TA. A verified
firmware-provider implementation and hardware-derived kicker-mode decision
are still required before activation.

The common firmware header exposes a single SOS descriptor for PSP firmware
v1.0. The PSP TA v1.0 header contains five fixed legacy descriptors (XGMI,
RAS, HDCP, DTM and Secure Display). The Haiku parser validates their ranges
and now resolves borrowed component views using the same component-specific
base relationships as Linux. TA v2.0 packed descriptors are validated and
resolved separately because their 16-byte typed entries use payload-relative
offsets.

The current upstream bootloader command values are:

| Stage | Command |
|---|---:|
| SYS_DRV | `0x00010000` |
| SOS | `0x00020000` |
| KDB | `0x00080000` |
| SoC driver | `0x000B0000` |
| HADDRV (former debug driver) | `0x000C0000` |
| Interface driver | `0x000D0000` |
| RAS driver | `0x000E0000` |
| IP-key-manager driver | `0x000F0000` |
| SPL table | `0x10000000` |

The SOS image also contains a SYS_DRV region preceding the SOS region; Linux
derives SYS_DRV size from the SOS offset and loads it as a separate earlier
bootloader stage. The Haiku parser now resolves the SYS_DRV and SOS views using this
relationship and bounds-checks the final SOS range. PSP TA firmware is parsed
during microcode initialization but is not simply another bootloader LOAD_*
component; TA activation depends on the PSP KM ring/TA APIs and must be
implemented as a later phase.

A portable `psp_bootloader.*` state machine now models the verified PSP 14
bootloader stages through injected operations. It enforces the upstream order
(KDB, SPL, SYS_DRV, SoC driver, interface driver, HADDRV, RAS driver,
IP-key-manager driver, SOS), skips absent optional stages, validates the
1 MiB-aligned staging GPU address and 1 MiB firmware-size ceiling, clears the
full staging area before each copy, requires an explicit device-visibility
sync callback before each mailbox submission, bounds ready/sign-of-life waits
through platform callbacks, and applies the 20 ms pre-sOS-ready delay. It does not perform MMIO. A Haiku DMA staging-area provider and composite
platform callback adapter now exist, but neither is wired into driver startup
or the PSP boot path.

## PSP kernel-mode ring and Trusted Application command ABI

The portable `kernel/psp_km_ring.*` layer now models the PSP GPCOM/KM
interface structures without activating the ring:

- The ring frame matches the upstream 64-byte `psp_gfx_rb_frame` layout,
  with command-buffer and fence GPU addresses split into low/high dwords and
  all reserved fields zeroed.
- The ring-pointer helper translates a dword write pointer into a 64-byte
  frame slot in a 4 KiB ring, rejects non-frame-aligned/out-of-range pointers,
  and computes the wrapped next pointer. It does not check producer/consumer
  occupancy, wait for a fence, or write the hardware doorbell.
- The TA command builders create the upstream 1 KiB GPCOM command-buffer
  header and LOAD_TA/LOAD_ASD, UNLOAD_TA and INVOKE_CMD payload fields in
  little-endian form. They validate required GPU-address alignment and
  persistent shared-buffer size alignment.
- The response reader extracts status and the returned TA session ID from
  the upstream response offsets. Callers must only read it after observing
  fence completion.

The ring mailbox registers are the following additional MPASP indices
from the same Linux PSP 14.0.2 register header:

| Register | Register index | BASE_IDX |
|---|---:|---:|
| `MPASP_SMN_C2PMSG_64` | `0x0080` | `0` |
| `MPASP_SMN_C2PMSG_67` | `0x0083` | `0` |
| `MPASP_SMN_C2PMSG_69` | `0x0085` | `0` |
| `MPASP_SMN_C2PMSG_70` | `0x0086` | `0` |
| `MPASP_SMN_C2PMSG_71` | `0x0087` | `0` |

A callback-driven ring-control state machine now models the non-SR-IOV
PSP 14 create/destroy handshake: wait for C2PMSG_64 ready, write the ring
GPU address to C2PMSG_69/70, write the 4 KiB size to C2PMSG_71, issue the KM
ring create command through C2PMSG_64, delay 20 ms, and wait for the response
flag. Destroy uses the upstream destroy command and the same bounded response
wait. C2PMSG_67 read/write helpers validate dword-frame pointer alignment.
This state machine is tested with fake callbacks only. `BuildPspV14KmRingControlIo()` now bridges the generic PSP mailbox callback
object to the ring-control callbacks, with an explicit C2PMSG register map.
The mailbox object must outlive the adapter. The only concrete BAR transport
provided by this branch remains read-only, so this adapter does not make ring
creation executable on hardware yet. A separate read-only snapshot now exposes C2PMSG_64 readiness and the
C2PMSG_67 write pointer through the MP0-base/BAR5 address calculator; the
snapshot cannot advance the pointer. `HaikuRdna4Device::ReadPspKmRingSnapshot()`
provides this diagnostic after IP Discovery acquisition.

A `PspV14TaSession` state machine now composes the TA command builders
into load/invoke/unload lifecycle operations. It accepts a submit-and-wait
callback with an explicit nonzero timeout; the callback must return only
after the corresponding fence completes or the timeout expires. It checks PSP
response status and the returned session ID on load, and preserves the loaded
state after transport or PSP errors so callers can retry. This does not
allocate TA GPU buffers or implement the ring submit/fence callback.

These are portable ABI and callback-driven protocol helpers only. No KM ring
GPU allocation, writable MMIO transport, device-integrated ring creation,
fence allocation/polling, concrete command submission, TA firmware staging,
or automatic TA initialization/invocation/unload is wired to the device. The ring must not be enabled until a Navi 48
GPU-visible memory allocator, DMA synchronization policy, MP0 register
transport and error/timeout recovery are integrated and validated.

Upstream Linux references:
- GPCOM frame and TA command structures:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/psp_gfx_if.h
- KM ring producer, frame submission and TA command preparation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/amdgpu_psp.c
- PSP 14 ring create/destroy and write-pointer register protocol:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/psp_v14_0.c

## Upstream references

- Linux AMDGPU GC 12 firmware declarations and GFX12 implementation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/gfx_v12_0.c
- Linux AMDGPU SDMA 7 firmware declarations and implementation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v7_0.c
- Linux AMDGPU PSP 14 implementation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/psp_v14_0.c
- Linux MP0/MPASP register indices:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/include/asic_reg/mp/mp_14_0_2_offset.h
- Linux SOC15 register-base translation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/soc15_common.h
- Linux IP Discovery hardware-ID mapping (MP0_HWID = 255):
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/include/soc15_hw_ip.h
- Linux firmware repository and per-file provenance/license metadata:
  https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/WHENCE

## Validation status

A portable PSP common-header and legacy descriptor validator now exists at
`kernel/psp_firmware.*`, with synthetic SOS and multi-component TA tests. It
checks exact file size, header format, IP major/minor, payload bounds, and
legacy descriptor ranges; it can read descriptor metadata without assigning
generic pointer semantics. It does not authenticate signatures, validate a
CRC, resolve the PSP-specific TA component relationships, parse newer PSP
descriptor formats, or allocate DMA memory. The portable bootloader state
machine emits the verified command sequence only through injected callbacks.
Each component is copied only after the staging area is cleared, then the
platform must explicitly synchronize CPU writes for device visibility before
the mailbox doorbell. The DMA allocator and staging provider exist, and their callback
contract is tested. On the supported x86_64 coherent-PCIe target, the current
sync callback uses a memory write barrier; there is no generic non-coherent
cache-maintenance implementation. A read-only PSP MMIO reader exists and is
tested against a synthetic BAR buffer, but it is not integrated into driver
startup or verified on hardware. There is no mailbox write path.
The DMA staging-buffer provider and PSP callback adapter exist as isolated
components, but are not integrated into driver startup and do not issue
mailbox writes. SMU/GFX/SDMA firmware boot, DMUB initialization, scanout, and
physical Navi 44/Navi 48 validation are not implemented. The current Haiku
kernel add-on remains probe-only.


## Haiku PSP staging allocation boundary

The kernel-side staging provider now allocates a 2 MiB `B_32_BIT_CONTIGUOUS`
area, obtains its physical map, translates the base and selected 1 MiB-aligned
subrange through the PCI module's `ram_address()`, and verifies that the
selected 1 MiB buffer fits entirely inside the allocation. It rejects a
non-contiguous/incomplete map, address overflow, failed translation, or a
GPU address that cannot be represented by the PSP C2PMSG36 MiB-address field.
The address field is checked in MiB units (32-bit field), not incorrectly
restricted to a 32-bit byte address.

The provider exposes clear/copy/sync callbacks compatible with the portable
bootloader. On the supported x86_64 coherent-PCIe target, sync uses Haiku's
`memory_write_barrier()` to order CPU stores before mailbox submission. This
is not a generic cache-maintenance implementation for non-coherent platforms.
The allocator is not wired into driver startup, PCI bus mastering remains
disabled, and no PSP MMIO command is issued.


The PSP staging allocator's address selection is factored into the portable
`psp_dma_layout` helper. Its tests cover already-aligned and unaligned bus
addresses, insufficient allocation tail space, null output, zero/oversized
ranges, arithmetic overflow, and the C2PMSG36 MiB-field width. This tests the
layout arithmetic independently; it does not simulate Haiku area allocation,
PCI DMA translation, cache coherency, or device behavior.
