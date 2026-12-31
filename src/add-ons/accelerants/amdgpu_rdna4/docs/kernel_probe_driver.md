# RDNA4 kernel PCI probe driver

## Current implementation

The kernel add-on lives at
`src/add-ons/kernel/drivers/graphics/amdgpu_rdna4` and is included by the
graphics drivers parent Jamfile. It is intentionally a **probe-only** module:

- Enumerates AMD display-class PCI functions whose IDs are present in the
  conservative RDNA4 table.
- Accepts only type-0 PCI headers and checks the display/VGA class.
- Translates Haiku's six host-view BAR descriptors into the portable resource
  validator and verifies that BAR5 is an independent memory BAR. It also
  rejects the case where a 64-bit BAR4 consumes BAR5.
- Publishes a diagnostic device node with a versioned
  `RDNA4_IOCTL_GET_DEVICE_INFO` request. The returned ABI marks the device
  `PROBE_ONLY` and reports whether BAR5 metadata passed validation.
- Does not expose physical addresses or kernel pointers to userspace.

## Explicitly not enabled

This module does not reserve the PCI function, change PCI command bits, map
BAR5, enable bus mastering, reset the ASIC, access SMN/MMIO, read PSP scratch
registers, acquire the discovery TMR, load firmware, initialize display IP,
publish an accelerant signature, or submit GPU commands. The device's
`B_GET_ACCELERANT_SIGNATURE` request therefore remains unsupported, so this
probe module is not a display driver and must not be mistaken for working
scanout support.

This is deliberate: until Navi48 register mapping, PSP/TMR initialization,
memory-controller setup, DCN401 display resource construction and cleanup
have been verified, claiming or initializing the GPU could interfere with
boot display fallback. The next stage is a separately reviewed device
lifecycle that reserves the function, maps the validated BAR5 aperture, and
owns teardown before any hardware writes are enabled.
A platform adapter is now present in
`kernel/haiku_mmio_platform.h/.cpp`: it maps a previously validated BAR5
range with Haiku's kernel physical-memory API and supplies a mutex plus
microsecond-delay implementation for the AUX engine. The probe module does
not call it. PCI reservation, mapping ownership, IP Discovery-derived
register-offset attachment and teardown must be integrated as one device
lifecycle before the mapped window is used.


## Build and validation

The Jamfile integration is present. CI performs a host-side syntax check
against Haiku's source headers for the probe driver and MMIO platform adapter,
but a full Haiku kernel cross-build has not yet been performed. The portable BAR validator and device ABI have host tests; the
probe add-on itself still requires a real Haiku build and runtime smoke test.

A further composition layer, `kernel/haiku_aux_device.h/.cpp`, now owns the
ordering of BAR5 mapping, the copied IP-discovery register-offset array, the
selected AUX instance, DCN401 register engine, transaction backend and
`DpAuxChannel`. Its teardown deletes the protocol/backend/hardware/window
objects before unmapping BAR5. The wrapper is syntax-checked in CI but is not
constructed by the probe driver, because the probe driver does not yet own the
PCI function or an acquired discovery blob.

A separate `HaikuDcn401DeviceLease` now wraps the PCI module's
`reserve_device()` / `unreserve_device()` calls and the BAR5 area mapping.
It unmaps before unreserving and retains its lease state if release fails so
the owner can retry. It deliberately does not set PCI command bits or enable
bus mastering. The probe-only module still does not instantiate this lease;
a real device owner must do so only after its attach/error/teardown paths are
ready.

The top-level `HaikuRdna4Device` composes the PCI lease with the AUX wrapper.
It reserves the PCI function, maps BAR5 once, initializes the AUX engine over
that externally owned mapping using caller-supplied discovery offsets, then
tears down the AUX engine before unmapping and unreserving. It saves the original PCI command register and enables only memory decoding
after reservation, then restores only that bit before unreserving. It never
enables bus mastering. The caller must
quiesce AUX users before teardown and must provide validated DCN register
offsets; the probe driver does not yet construct this object.

## Early discovery bootstrap and TMR reader

`Dcn401DiscoveryRegisterReader` and
`HaikuDcn401DiscoveryRegisters` read the SoC-consistent early registers
documented in Linux `amdgpu_discovery.c`: `RCC_CONFIG_MEMSIZE`,
`RCC_HW_DEBUG` (VF fallback), `MP0_SMN_C2PMSG_33`, and
`DRIVER_SCRATCH_0..2`. Bare-metal devices poll the IFWI-ready bit for up to
two seconds; a timeout is reported in the snapshot and the remaining register
reads follow Linux's best-effort behavior. Virtual functions skip the IFWI
poll and use the `RCC_HW_DEBUG` fallback when the memory-size register is
zero.

`ReadVramViaMmIndex()` and `WriteVramViaMmIndex()` implement Linux's indexed
VRAM access path using `MM_INDEX` (0), `MM_INDEX_HI` (6) and `MM_DATA` (1),
including the 64-bit address split and a serialized register transaction. The Haiku TMR reader
uses this path for VRAM, maps ACPI/system memory read-only, and delegates
reservation/release to an injected `HaikuTmrReservationOps` provider. The
caller can read the default TMR signature through this path before applying
the snapshot and resolving the TMR location.

The top-level device now exposes staged `AcquirePci()`,
`ReadTmrSnapshot()`, `ApplyTmrSnapshot()`, and `InitializeAux()` phases,
plus the mapped BAR5 pointer/size. The global discovery reader uses the
already-owned BAR5 mapping and is shut down before the PCI lease is released.
The top-level device can now create and own a `HaikuDiscoveryTmrReader`
after PCI acquisition. The reader tracks its reservation and releases it
during destruction, before the BAR5 lease is released. A concrete `HaikuDcn401VramReservationOps` provider now manages VRAM-resident
TMR reservations through a fixed-capacity range allocator and exposes
allocate/free operations for future scanout and command buffers. It tracks
address ranges only; it does not map VRAM or program the memory controller.
`HaikuDcn401VramAccess` exposes CPU read/write operations over the same
MM_INDEX lock used by the TMR reader. It bounds accesses to the discovered VRAM
size and requires the entire range to lie within a normal allocated range;
TMR-reserved and free ranges cannot be written through this interface. This is
a correctness/bring-up path, not a fast BAR aperture or scanout mapping.

Scratch-register TMR in system RAM still requires a physical-range reservation
provider. `HaikuRdna4Device::AcquireDiscoveryTable()` now connects the phases:
read the global register snapshot, create the persistent TMR reader, verify
the default VRAM signature, apply ACPI fallback metadata, resolve/reserve the
TMR, read and parse the IP Discovery binary, and retain the reservation for
device lifetime. `InitializeAuxFromDiscovery()` then finds the discovered
DCN401 display IP instance, converts its 64-bit base-address entries into the
32-bit dword offsets expected by AMDGPU, and initializes the selected AUX
engine. Shutdown releases the retained TMR reservation before deleting the
reader and releasing BAR5.

The probe driver still does not instantiate this lifecycle. The VRAM range provider is implemented but not yet connected to a VRAM
mapping/GTT manager. System-RAM scratch TMR reservation remains unsupported.
The MM_INDEX semaphore must be shared with later VRAM indexed-access users
before concurrent memory-manager operation.
