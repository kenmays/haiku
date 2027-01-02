# AMD IP Discovery v4 porting notes

## Implemented parser

`kernel/ip_discovery.cpp` parses an already-acquired AMD IP Discovery binary.
The implementation currently accepts binary-header major versions 0, 1 and 2,
and requires IP Discovery table version 4. It validates:

- binary signature and declared binary length;
- binary checksum (16-bit byte sum beginning after the checksum field);
- fixed eight-entry v0/v1 table list or counted v2 list, v2 table ID, offset,
  inner table size, signature and table checksum;
- die count, absolute die offsets, and die IDs matched against the corresponding
  die-info records (not assumed to equal their list ordinal);
- each variable-length IP v4 record, hardware ID, instance and base-address
  count;
- 32-bit or 64-bit base-address encoding selected by the v4 header flag.

The parser does not acquire the discovery blob, access VRAM/TMR, talk to PSP,
or reserve/release the TMR. Those operations are deliberately separate because
they depend on GPU memory initialization and the PSP mailbox protocol. Linux
AMDGPU obtains the discovery blob from the VRAM TMR, reserved system memory,
PSP mailbox, or an explicitly supplied firmware file depending on platform
state. Haiku now has a read-only ACPI-reserved system-memory mapping adapter
for the fallback path; VRAM access, PSP scratch/IFWI handling and TMR
reservation remain unimplemented.

## DCN401 display block identity

Do not look for a literal `DCN_HWID` in the discovery table. Linux's logical
`DCE_HWIP` mapping maps to `DMU_HWID`, whose hardware ID is **271** in
`drivers/gpu/drm/amd/include/soc15_hw_ip.h`. The portable helper
`FindDcn401DisplayIp()` uses this mapping and requires the caller to specify
die and instance. This is a logical-to-physical identity mapping; it does not
prove the selected base-address array is the final DCN register-offset array
for every board. The next integration step must compare the discovered DMU
instance and its base-address list with the exact Navi48/DCN401 register
resource construction before feeding it to `dcnRegOffsets[]`.

The synthetic test's hardware ID 271 validates the mapping contract; it is
not a captured Navi48 firmware binary. A real Navi48 IP Discovery blob is
still required to validate the actual instance, version and base-address
values.
The helper `BuildDcn401RegisterOffsets()` applies Linux AMDGPU's
normalization rule before a discovered base-address array is used as
`reg_offset[DCE_HWIP][instance]`: 32-bit values are kept as 32-bit dword
offsets; for a v4 table using 64-bit base addresses, only the low 30 bits of
the low dword are retained (`lower_32_bits(address) & 0x3fffffff`). The high
bits use ASIC-specific encoding and are not copied into the generic register
offset array. This matches the upstream `amdgpu_discovery_reg_base_init()`
behavior. The normalized array is the input to `Dcn401AuxMmioWindow`, which calculates
`(dcnRegOffsets[baseIndex] + generatedRegisterIndex) * 4` with BAR bounds
checks. The real Navi48 IP Discovery blob is still required to validate the
actual instance, version and base-address values before hardware access.


## Upstream reference points

- Linux `drivers/gpu/drm/amd/include/discovery.h`: binary header, table info,
  IP Discovery header, die header and variable-size IP v4 record layout.
- Linux `drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c`: binary/table
  signature and checksum validation, die/IP traversal and logical HWIP map.
- Linux `drivers/gpu/drm/amd/include/soc15_hw_ip.h`: `DMU_HWID = 271`.

The parser intentionally does not copy Linux structures or rely on unaligned
casts. It reads little-endian fields bytewise and performs range checks before
every variable-length access.

## TMR location resolution

`kernel/discovery_tmr.cpp` implements the location-selection portion of
AMDGPU's discovery TMR flow. The constants follow Linux
`amdgpu_discovery.h`: a default discovery buffer size of 10 KiB and a
placement 64 KiB before the end of the TMR/VRAM region.

Selection order:

1. If the default VRAM location already contains the binary signature, use
   that location.
2. Otherwise, if PSP-published driver scratch registers provide a nonzero TMR
   size, use their 64-bit offset and supplied size. The caller must identify
   whether the region is VRAM or system memory from the discovered memory
   configuration.
3. If VRAM is unavailable and no scratch location is published, use the ACPI
   TMR range and place the discovery buffer at its final 64 KiB.

The resolver distinguishes VRAM from system memory, validates overflow and
range sizes, and checks scratch ranges against the reported VRAM size when
applicable. The resolver itself does not perform IFWI-ready polling, issue PSP mailbox
requests, reserve the TMR, or copy from VRAM. The separate global-register
reader now handles IFWI polling, memory-size and scratch-register reads. The
ACPI mapping operation is implemented
separately by `HaikuSystemMemoryTmrReader` as a read-only, page-aligned
`map_physical_memory()` area; that adapter does not implement VRAM or
scratch-register reservation. The synthetic tests validate the resolver only;
they are not evidence of a captured board's PSP scratch values.

## Acquisition coordinator

`kernel/discovery_acquire.cpp` joins the TMR resolver to the v4 parser
through a narrow `DiscoveryTmrReader` interface. It checks caller buffer
capacity, reserves the TMR when requested, reads VRAM or maps the ACPI/system
memory range read-only, copies the bytes into caller-owned storage, and parses
the table. Any read, map or parse failure releases a reservation acquired by
the current attempt. Successful acquisitions retain the reservation until
`ReleaseAcquiredIpDiscovery()` is called.

The interface is deliberately platform-neutral. Haiku's
`HaikuSystemMemoryTmrReader` implements read-only physical mapping for the
ACPI-reserved fallback only. Its VRAM read and TMR reservation operations
intentionally fail until the GPU memory aperture, PSP ownership and exact
Navi48 scratch-register sequence are implemented. The probe-only driver does
not yet instantiate `HaikuDcn401DiscoveryRegisters` or the acquisition
coordinator.
The fake-reader test validates coordinator rollback only; the ACPI mapper has
a kernel syntax check but no physical firmware-region validation.


### Scratch-register address-space hardening (2026-12-31)

The resolver previously treated a nonzero PSP scratch address as system
memory whenever the reported VRAM size was zero. That inference is unsafe:
the scratch registers provide an address and size, not by themselves a
validated physical-vs-VRAM classification.

The resolver now requires the caller to supply an explicit
`DiscoveryTmrScratchAddressSpace`. Only an explicitly classified VRAM
scratch range is currently accepted. Unknown and system-memory scratch
ranges return `UnsupportedScratchAddressSpace` until the system-memory
reservation/verification lease exists. The ACPI-reserved fallback remains
separate and continues to be read-only mapping scaffolding; it does not
grant scratch-register data permission to map arbitrary physical memory.

Tests now cover explicit VRAM classification, rejection of unknown/system
memory scratch classification, and overflow independently. This is a
fail-closed boundary, not evidence that Navi48's actual PSP scratch values
have been captured or that a live TMR can yet be acquired.
