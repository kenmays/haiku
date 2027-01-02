# DCN401 AUX engine porting notes

This note records the upstream Linux implementation points that must be
preserved when implementing the Haiku MMIO backend. It is deliberately not a
register-programming implementation.

## DCN401 construction path

In Linux `drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c`:

- DCN401 allocates five `dce110_aux_registers` entries.
- The per-instance register list is assembled from
  `AUX_COMMON_REG_LIST0_RI(id)`, with `AUXN_IMPCAL` and `AUXP_IMPCAL`
  explicitly initialized to zero, plus the AUX reset mask.
- Because both impedance-calibration register indices are zero, the reused
  DCE110 engine's `if (REG(AUXN_IMPCAL))` calibration block is skipped on
  DCN401. Do not port or execute the DCE110 AUXN/AUXP calibration sequence
  for this DCN401 path. This is an important generation-specific distinction.
- The AUX field shift/mask tables use `DCN_AUX_MASK_SH_LIST(__SHIFT)` and
  `DCN_AUX_MASK_SH_LIST(_MASK)`.
- `dcn401_aux_engine_create()` calls
  `dce110_aux_engine_construct()` with the selected instance, register table,
  masks, shifts, and the DCN capability for extended AUX timeout support.

The relevant upstream sources are:

- `drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c`
- `drivers/gpu/drm/amd/display/dc/dce/dce_aux.c`
- `drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_4_1_0_offset.h`
- `drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_4_1_0_sh_mask.h`

## Generated register indices

The Linux DCN 4.1.0 offset header lists AUX0 registers in register-index
space (not byte offsets relative to a Haiku-mapped BAR):

| Register | Generated index | Base index |
| --- | ---: | ---: |
| DP_AUX0_AUX_CONTROL | 0x16b2 | 2 |
| DP_AUX0_AUX_SW_CONTROL | 0x16b3 | 2 |
| DP_AUX0_AUX_ARB_CONTROL | 0x16b4 | 2 |
| DP_AUX0_AUX_INTERRUPT_CONTROL | 0x16b5 | 2 |
| DP_AUX0_AUX_SW_STATUS | 0x16b6 | 2 |
| DP_AUX0_AUX_LS_STATUS | 0x16b7 | 2 |
| DP_AUX0_AUX_SW_DATA | 0x16b8 | 2 |
| DP_AUX0_AUX_LS_DATA | 0x16b9 | 2 |
| DP_AUX0_AUX_DPHY_TX_REF_CONTROL | 0x16ba | 2 |
| DP_AUX0_AUX_DPHY_TX_CONTROL | 0x16bb | 2 |
| DP_AUX0_AUX_DPHY_RX_CONTROL0 | 0x16bc | 2 |
| DP_AUX0_AUX_DPHY_RX_CONTROL1 | 0x16bd | 2 |
| DP_AUX0_AUX_DPHY_TX_STATUS | 0x16be | 2 |
| DP_AUX0_AUX_DPHY_RX_STATUS | 0x16bf | 2 |
| DP_AUX0_AUX_PHY_WAKE_CNTL | 0x16c1 | 2 |
| DP_AUX0_AUX_PHY_WAKE_STATUS | 0x16c2 | 2 |

These values are a register-map cross-check only. Do not multiply by four,
add a guessed base, or treat them as physical MMIO byte offsets. The Haiku
backend must port the exact generated register-list/address translation and
BAR aperture mapping from the matching DCN401 IP integration.

### AUX0 field masks used by the implementation

The register-index backend uses these generated DCN 4.1.0 field definitions:

| Register | Field | Mask | Shift |
| --- | --- | ---: | ---: |
| AUX_CONTROL | AUX_EN | 0x00000001 | 0 |
| AUX_CONTROL | AUX_RESET | 0x00000010 | 4 |
| AUX_CONTROL | AUX_RESET_DONE | 0x00000020 | 5 |
| AUX_ARB_CONTROL | AUX_REG_RW_CNTL_STATUS | 0x0000000c | 2 |
| AUX_ARB_CONTROL | AUX_SW_USE_AUX_REG_REQ | 0x00010000 | 16 |
| AUX_ARB_CONTROL | AUX_SW_DONE_USING_AUX_REG | 0x00020000 | 17 |
| AUX_INTERRUPT_CONTROL | AUX_SW_DONE_ACK | 0x00000002 | 1 |
| AUX_SW_CONTROL | AUX_SW_GO | 0x00000001 | 0 |
| AUX_SW_CONTROL | AUX_SW_START_DELAY | 0x000000f0 | 4 |
| AUX_SW_CONTROL | AUX_SW_WR_BYTES | 0x001f0000 | 16 |
| AUX_SW_STATUS | AUX_SW_DONE | 0x00000001 | 0 |
| AUX_SW_STATUS | AUX_SW_HPD_DISCON | 0x00000200 | 9 |
| AUX_SW_STATUS | AUX_SW_RX_TIMEOUT_STATE | 0x00000070 | 4 |
| AUX_SW_STATUS | AUX_SW_RX_TIMEOUT | 0x00000080 | 7 |
| AUX_SW_STATUS | AUX_SW_RX_INVALID_STOP | 0x00004000 | 14 |
| AUX_SW_STATUS | AUX_SW_RX_RECV_NO_DET | 0x00100000 | 20 |
| AUX_SW_STATUS | AUX_SW_RX_RECV_INVALID_H | 0x00400000 | 22 |
| AUX_SW_STATUS | AUX_SW_RX_RECV_INVALID_L | 0x00800000 | 23 |
| AUX_SW_STATUS | AUX_SW_REPLY_BYTE_COUNT | 0x1f000000 | 24 |
| AUX_SW_DATA | AUX_SW_DATA_RW | 0x00000001 | 0 |
| AUX_SW_DATA | AUX_SW_DATA | 0x0000ff00 | 8 |
| AUX_SW_DATA | AUX_SW_INDEX | 0x001f0000 | 16 |
| AUX_SW_DATA | AUX_SW_AUTOINCREMENT_DISABLE | 0x80000000 | 31 |

## Transaction behavior to preserve

The upstream DCE110 engine implementation reused by DCN401 performs the
following high-level sequence:

1. Acquire the AUX engine and ensure it is available; engine ownership is
   separate from the AUX transaction itself.
2. On DCN401, skip the AUXN/AUXP impedance-calibration sequence: the resource
   table sets both register indices to zero, so the DCE110 conditional path is
   disabled. Other DCE generations that provide those registers may require
   their generation-specific calibration sequence.
3. Acknowledge the prior software-done interrupt/status.
4. Wait for the previous AUX software transaction to become idle.
5. Program start delay and the write-byte count. The hardware byte count
   includes the four-bit command header and 20-bit address; a nonzero
   request also includes the payload-length byte. Write payload bytes only
   for write operations.
6. Compose the command and 20-bit address into the AUX software data FIFO,
   program payload bytes, and set AUX_SW_GO.
7. Poll AUX_SW_STATUS for completion, while treating HPD-low as an immediate
   disconnect. Distinguish timeout and malformed-reply status.
8. Read the reply status byte first, then read no more than the caller's
   requested payload size. ACK, NACK, and DEFER handling belongs in the
   protocol layer; the hardware engine reports the raw reply.
9. Release the engine on every exit path.

Haiku has both a bounded `Dcn401AuxBackend` transaction adapter and a
register-index-level `Dcn401AuxMmioHardware` implementation. The latter still
requires the platform MMIO translation and does not implement impedance
calibration, pin mux, or board-specific HPD routing.

## Exact Linux register-address translation

The remaining address calculation is now confirmed from upstream:

- DCN401's register-list macros compute
  `ctx->dcn_reg_offsets[reg##_BASE_IDX] + reg`.
- `amdgpu_dm` supplies `adev->reg_offset[DCE_HWIP][0]` as
  `dcn_reg_offsets`.
- The AMDGPU discovery parser populates `adev->reg_offset[hw_ip][instance]`
  from the IP-discovery table's `base_address`.
- `amdgpu_device_rreg/wreg` then accesses
  `rmmio + (registerIndex * 4)`.

Accordingly, the complete mapping is:

`byteOffset = (dcnRegOffsets[baseIndex] + generatedRegisterIndex) * 4`

`Dcn401AuxMmioWindow` implements this checked calculation, including BAR
bounds checks and ordered volatile 32-bit access. It deliberately receives
the DCN segment-base array rather than hardcoding the Navi48 DCN base. The
Haiku kernel still needs to parse/populate the correct Navi48 IP-discovery
base-address array and map the matching MMIO BAR before this adapter can be
used on hardware.

## Haiku register-index transaction implementation

`display/dp21/dcn401_aux_mmio.h/.cpp` now implements the register-index-level
transaction engine for the AUX0 map above. It handles the software ownership
request/release, AUX enable/reset handshake, prior-done acknowledgement,
software FIFO command/address/length/payload programming, GO trigger, bounded
completion polling, HPD/timeout/invalid-reply detection, reply-byte extraction,
payload FIFO reads, and abort/reset cleanup.

The `Dcn401AuxMmioWindow` implements the checked register-index/base-index to
mapped-MMIO translation and ordering. Haiku must supply the correctly mapped
BAR, the DCN segment-base array parsed from IP discovery, and platform locking/delay hooks. The supplied `Dcn401Navi48Aux0RegisterMap()`
contains only the verified AUX0 generated indices; other AUX instances must
be populated from their own generated register definitions and board routing.

The current port intentionally does not implement AUXN/AUXP
impedance-calibration acknowledgement/override. This is not an outstanding
DCN401 task: the Linux DCN401 resource table explicitly supplies zero register
indices for both signals, which disables the DCE110 calibration branch. Do not
invent or substitute calibration registers. GPIO pad
mux, I3C/PAD setup, AtomBIOS connector mapping, HPD interrupt wiring, and
physical hardware validation also remain outstanding.

## Implementation gate

Before enabling this path on hardware:

- Acquire the Navi48 IP Discovery TMR through the real PSP/scratch/VRAM or
  firmware-reserved-memory path and feed its parsed `dcn_reg_offsets[]` to
  `HaikuDcn401AuxDevice::Initialize()`.
- Reserve the PCI function and establish the required memory-space decode
  before calling `MapDcn401RegisterBar()`; the probe-only driver currently
  does not reserve or map hardware.
- Verify instance-to-connector/AUX-channel mapping from AtomBIOS board data.
- Add board-specific GPIO/pad mux, HPD and interrupt handling.
- Validate the already implemented engine ownership, software-done
  acknowledgement, FIFO programming, completion decode, timeout, HPD-low
  handling, and reset against captured Navi48 AUX transactions and monitor
  EDID reads.
- Preserve the DCN401-specific absence of AUXN/AUXP calibration registers;
  do not add the DCE110 calibration sequence to this generation.

## Upstream references

- [Linux DCN401 resource construction](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c)
- [Linux DCE AUX engine implementation](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/dce/dce_aux.c)
- [Linux DCN 4.1.0 register offsets](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_4_1_0_offset.h)
- [Linux DCN 4.1.0 register masks](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_4_1_0_sh_mask.h)

## PCI register BAR selection

The matching Linux AMDGPU implementation selects PCI resource index 5 for
ASICs at Bonaire and newer, and index 2 only for older ASICs. Navi 48/RDNA4
therefore uses **BAR5** for the register MMIO aperture; BAR0 is the VRAM
aperture and must not be substituted for the register window.

The Haiku PCI bus manager exposes six type-0 BAR entries through
`pci_info.u.h0.base_registers[]`, `base_registers_pci[]`,
`base_register_sizes[]`, and `base_register_flags[]`. For the physical
MMIO mapping address, use the host-view `base_registers[5]` value, matching
the host physical resource returned by Linux `pci_resource_start()`; do not
substitute `base_registers_pci[5]`, which is the PCI-bus view. The platform
adapter must translate the selected BAR5 entry into `PciBarResource` and pass
all six descriptors to `GetDcn401RegisterBar()`. The portable validator checks that BAR5 is a
nonempty memory resource, has 32-bit alignment, is representable by the
platform descriptor, and does not overflow the physical address range. It
returns the validated physical base and size; it does not map the BAR.

Do not map BAR5 until the PCI function is reserved and the PCI command register
has the required memory-space and bus-master settings established by the
kernel's device lifecycle. Do not enable bus mastering or issue GPU commands
as part of this BAR validation helper. The 64-bit BAR5 case is rejected
because a 64-bit BAR at slot 5 would require a nonexistent following BAR
slot; it must be treated as invalid PCI resource metadata.

Upstream references:

- Linux AMDGPU register aperture mapping:
  `drivers/gpu/drm/amd/amdgpu/amdgpu_device.c` selects resource 5 for modern
  ASICs and maps that resource as the register window.
- Haiku PCI resource layout:
  `headers/os/drivers/PCI.h` defines six type-0 BAR base, size, and flag
  entries, including memory-vs-I/O and 32-vs-64-bit attributes.
- Haiku kernel mapping API:
  `map_physical_memory()` maps the physical BAR range into kernel virtual
  memory after resource validation.

## Verified AUX0-AUX3 register indices

The portable register-map factory now supplies all four Navi48 AUX engines
from the Linux DCN 4.1.0 generated offset header. Every register uses base
index 2; the values below are register indices (dword-addressed generated
indices), not byte offsets into BAR5.

| AUX | CONTROL | SW_CONTROL | ARB_CONTROL | INTERRUPT_CONTROL | SW_STATUS | SW_DATA |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| AUX0 | 0x16b2 | 0x16b3 | 0x16b4 | 0x16b5 | 0x16b6 | 0x16b8 |
| AUX1 | 0x16ce | 0x16cf | 0x16d0 | 0x16d1 | 0x16d2 | 0x16d4 |
| AUX2 | 0x16ea | 0x16eb | 0x16ec | 0x16ed | 0x16ee | 0x16f0 |
| AUX3 | 0x1706 | 0x1707 | 0x1708 | 0x1709 | 0x170a | 0x170c |

The AUX reset mask is `0x10` for all four instances. These values were
cross-checked against `dcn_4_1_0_offset.h` and
`dcn_4_1_0_sh_mask.h`; the portable test checks all four maps. The caller
must provide the selected segment base through the discovered
`dcn_reg_offsets[]` array; `Dcn401AuxMmioWindow` then applies the checked
base-index translation into the mapped BAR5 window.

## Haiku kernel adapter and lifecycle wrapper

`kernel/haiku_mmio_platform.cpp` maps a validated BAR5 range with
`map_physical_memory()`, unmaps it with `delete_area()`, and provides a
kernel semaphore for serialized AUX register access plus `snooze()` for
bounded polling delays. The map helper validates BAR index, size, alignment
and address-width constraints before requesting a kernel mapping.

`kernel/haiku_aux_device.cpp` composes this mapping with the copied
IP-discovery-derived `dcnRegOffsets[]`, one selected AUX0–AUX3 register map,
the DCN401 MMIO hardware engine, the transaction backend and the native
`DpAuxChannel`. Shutdown first aborts/releases AUX engine ownership, deletes
the channel/backend/hardware/window in dependency order, and only then unmaps
BAR5. Callers must stop concurrent AUX users before shutdown.

This wrapper is syntax-checked against Haiku source headers, but the probe-only
driver does not instantiate it. A live device lifecycle must first reserve the
PCI function and acquire/validate the IP Discovery blob, then pass the
resulting register-offset array. No physical AUX transaction has been tested.
