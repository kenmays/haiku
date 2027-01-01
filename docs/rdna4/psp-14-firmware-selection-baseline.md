# PSP 14.x firmware selection baseline — Navi48

## Pinned upstream reference

This audit pins the Linux reference to **upstream Linux v6.16** rather than mixing behavior from different kernel snapshots.

Relevant source files:

- `drivers/gpu/drm/amd/amdgpu/psp_v14_0.c`
  - blob SHA: `256288c6cd78ef968130f368676adea484532776`
  - declares firmware for PSP 14.0.2 SOS/TA, 14.0.3 SOS/TA, and 14.0.5 TOC/TA;
  - its firmware initialization switch handles PSP IP 14.0.2 and 14.0.3 with SOS+TA, and 14.0.5 with TOC+TA.
- `drivers/gpu/drm/amd/amdgpu/amdgpu_psp.c`
  - blob SHA: `c14f63cefe67392144db5e827d173b71aff1e2ee`
  - constructs SOS/TA names from the MP0 IP-version prefix;
  - appends `_kicker` when `amdgpu_is_kicker_fw(adev)` is true for both SOS and TA.
- `drivers/gpu/drm/amd/amdgpu/amdgpu_ucode.c`
  - `amdgpu_ucode_ip_version_decode()` creates `psp_<major>_<minor>_<revision>` from the discovered MP0 IP version unless a legacy naming override applies.
- `drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c`
  - selects `psp_v14_0_ip_block` for MP0 IP 14.0.2, 14.0.3 and 14.0.5.

Pinned upstream browser references:

- https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/psp_v14_0.c
- https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/amdgpu_psp.c
- https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/amdgpu_ucode.c
- https://github.com/torvalds/linux/blob/v6.16/drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c

## Verified firmware-name matrix

| Discovered MP0 IP | Normal SOS | Normal TA | Kicker SOS | Kicker TA | PSP boot path in v6.16 |
|---|---|---|---|---|---|
| 14.0.2 | `psp_14_0_2_sos.bin` | `psp_14_0_2_ta.bin` | `psp_14_0_2_sos_kicker.bin` | `psp_14_0_2_ta_kicker.bin` | SOS + TA |
| 14.0.3 | `psp_14_0_3_sos.bin` | `psp_14_0_3_ta.bin` | `psp_14_0_3_sos_kicker.bin` | `psp_14_0_3_ta_kicker.bin` | SOS + TA |
| 14.0.5 | Not selected | Not selected | Not selected | Not selected | TOC + TA; not this Haiku SOS boot path |

The kicker suffix is not a special PSP 14.0.3-only feature. In the pinned upstream code, both supported SOS+TA revisions call the same helpers, and those helpers select the kicker filename based on the global kicker-firmware mode.

## Haiku correction

The Haiku selector in `kernel/psp_firmware.cpp` previously rejected kicker mode for MP0 14.0.2 while allowing it for 14.0.3. This did not match the v6.16 upstream call path.

The selector now constructs the kicker SOS and TA names for **both** 14.0.2 and 14.0.3. The PSP firmware test now asserts both 14.0.2 kicker filenames and exercises acquisition/release through the fake provider. Unsupported MP0 revisions, including 14.0.5, remain rejected by the SOS+TA bundle selector because upstream uses a different TOC+TA path for 14.0.5.

## Important Navi48 qualification boundary

Do not infer the PSP MP0 revision from the PCI ID alone. The Haiku device obtains MP0 major/minor/revision from the parsed IP Discovery table, then passes those exact values to `SelectPspV14FirmwareNames()`. This is the correct general structure: firmware selection is based on the discovered PSP IP, not an assumed retail-board mapping.

Before enabling firmware execution on Navi48 hardware:

1. Capture and validate the actual Navi48 IP Discovery MP0 version.
2. Verify the selected SOS and TA files exist in the chosen firmware package and match that MP0 prefix.
3. Validate their real headers and component layouts using the Haiku parser.
4. Verify the kicker-mode setting against the boot mode and firmware package.
5. Confirm that the DMA staging buffer is device-visible, aligned and coherent under Haiku's PCI/IOMMU rules.
6. Confirm the mailbox register base, PSP command IDs, bootloader readiness and sign-of-life semantics against the same upstream PSP revision and hardware docs.
7. Keep boot disabled on any unknown IP revision or missing firmware.

This audit does **not** claim that the current Haiku device owner boots PSP. It verifies the name-selection matrix and parser/bootloader foundations only. The driver still needs a production platform context, verified device-visible DMA mapping, lifecycle state machine, reset/error recovery and a privileged controlled boot interface before the hardware transaction can be enabled.
