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
4. Keep firmware buffers and command memory alive until PSP completion/fence
   confirms consumption. Bound every wait and return a recoverable error.
5. Do not enable bus mastering or issue DMA until DMA-visible memory,
   addressability, cache coherency, and IOMMU behavior are established.
6. Treat any PSP timeout, malformed response, or partial firmware load as a
   failed device initialization. Quiesce/reset only through a verified,
   generation-correct path.
7. Do not bundle binary firmware in this repository. Distribute firmware
   separately under the applicable linux-firmware / AMD redistribution terms;
   preserve provenance and license metadata for every image.

## Upstream references

- Linux AMDGPU GC 12 firmware declarations and GFX12 implementation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/gfx_v12_0.c
- Linux AMDGPU SDMA 7 firmware declarations and implementation:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/amdgpu/sdma_v7_0.c
- Linux AMDGPU PSP 14 implementation:
  https://github.com/torvalds/linux/tree/master/drivers/gpu/drm/amd/amdgpu
- Linux firmware repository and per-file provenance/license metadata:
  https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/tree/WHENCE

## Validation status

A portable PSP common-header and legacy descriptor validator now exists at
`kernel/psp_firmware.*`, with synthetic SOS and multi-component TA tests. It
checks exact file size, header format, IP major/minor, payload bounds, and
component ranges. It does not authenticate signatures, validate a CRC, parse
all newer PSP descriptor formats, allocate DMA memory, or issue PSP commands.
No PSP mailbox command path, SMU/GFX/SDMA firmware boot, DMUB initialization,
or physical Navi 44/Navi 48 validation is implemented yet. The
current Haiku kernel add-on remains probe-only.
