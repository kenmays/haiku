# AMD IP Discovery v4 porting notes

## Implemented parser

`kernel/ip_discovery.cpp` parses an already-acquired AMD IP Discovery binary.
The implementation currently accepts binary-header major versions 0, 1 and 2,
and requires IP Discovery table version 4. It validates:

- binary signature and declared binary length;
- binary checksum (16-bit byte sum beginning after the checksum field);
- table offset, inner table size, signature and table checksum;
- die count, absolute die offsets and die IDs;
- each variable-length IP v4 record, hardware ID, instance and base-address
  count;
- 32-bit or 64-bit base-address encoding selected by the v4 header flag.

The parser does not acquire the discovery blob, access VRAM/TMR, talk to PSP,
or reserve/release the TMR. Those operations are deliberately separate because
they depend on GPU memory initialization and the PSP mailbox protocol. Linux
AMDGPU obtains the discovery blob from the VRAM TMR, reserved system memory,
PSP mailbox, or an explicitly supplied firmware file depending on platform
state. The Haiku driver must implement and validate the appropriate source
before calling this parser.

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

## Upstream reference points

- Linux `drivers/gpu/drm/amd/include/discovery.h`: binary header, table info,
  IP Discovery header, die header and variable-size IP v4 record layout.
- Linux `drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c`: binary/table
  signature and checksum validation, die/IP traversal and logical HWIP map.
- Linux `drivers/gpu/drm/amd/include/soc15_hw_ip.h`: `DMU_HWID = 271`.

The parser intentionally does not copy Linux structures or rely on unaligned
casts. It reads little-endian fields bytewise and performs range checks before
every variable-length access.
