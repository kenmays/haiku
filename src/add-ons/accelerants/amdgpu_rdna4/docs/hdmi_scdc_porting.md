# HDMI SCDC and FRL porting notes

The portable SCDC helper uses a register-addressed DDC transport. The transport
must implement register reads as a combined I2C register-address/read operation
and writes as a register-address plus payload operation. No physical DDC/I2C
controller is implemented here.

## SCDC register map used

The SCDC 7-bit I2C address is `0x54`.

| Register | Address | Use in this driver |
| --- | ---: | --- |
| Sink Version | 0x01 | Detect sink SCDC support/version |
| Source Version | 0x02 | Advertise source SCDC version |
| Update 0 | 0x10 | Sink-to-source update flags; write-one acknowledgement |
| Update 1 | 0x11 | Reserved for later status support |
| TMDS Config | 0x20 | Scrambling enable and 1/40 clock ratio |
| Scrambler Status | 0x21 | Verify sink scrambling detection |
| Config 0 | 0x30 | Read-request enable; not yet exposed |
| Config 1 | 0x31 | FRL rate in low nibble, FFE level in high nibble |
| Status Flags 0 | 0x40 | Clock detect, channel locks, FLT_READY, DSC decode fail |
| LTP Request | 0x41-0x42 | Four per-lane training-pattern request nibbles |

FRL rate codes are defined as follows:

| Code | Link |
| ---: | --- |
| 0 | FRL disabled |
| 1 | 3 lanes × 3 Gbit/s |
| 2 | 3 lanes × 6 Gbit/s |
| 3 | 4 lanes × 6 Gbit/s |
| 4 | 4 lanes × 8 Gbit/s |
| 5 | 4 lanes × 10 Gbit/s |
| 6 | 4 lanes × 12 Gbit/s |

The two LTP request bytes are not a generic second status byte: low/high
nibbles of register 0x41 are lane 0/lane 1; low/high nibbles of register 0x42
are lane 2/lane 3. The implementation decodes all four lanes independently.

## Current implementation

`display/hdmi/scdc.h/.cpp` provides:

- Sink/source version access.
- Update-flag read and explicit write-one acknowledgement.
- TMDS scrambling and 1/40 clock-ratio configuration.
- Scrambler-detected status.
- FRL rate and FFE-level configuration.
- Clock detect, channel lock, FLT_READY and DSC failure status.
- Four-lane LTP request reads.

This layer is protocol/register access only. It does not implement a DDC
controller, DCN401 HDMI PHY, FRL training patterns, FFE electrical programming,
FRL state machine, FEC, DSC, or video packet scheduling.

## FRL sequencing reference

The upstream AMD Display Core FRL implementation in
`drivers/gpu/drm/amd/display/dc/link/protocols/link_hdmi_frl.c` shows the
important high-level ordering:

1. Clear any previously configured FRL rate before a fallback/retrain.
2. Read the sink SCDC version; a zero version means no FRL support.
3. Set the source version.
4. Poll Status Flags 0 for FLT_READY with a bounded timeout.
5. Program Config 1 with the selected FRL rate and the allowed FFE level.
6. Poll Update 0 for FRL_START / FLT_UPDATE.
7. On FLT_UPDATE, read LTP requests at 0x41-0x42, program each lane's PHY
   training pattern and electrical settings, then acknowledge the update bit.
8. Continue until the sink reports link readiness; then enable video/FEC
   processing and verify link stability.

The exact PHY pattern mapping, FFE behavior, update acknowledgement ordering,
timeout policy, and fallback behavior must be ported and validated against
HDMI 2.1/2.1b requirements and real hardware. Do not infer a complete FRL
training sequence from SCDC register access alone.

`display/hdmi/frl_training.h/.cpp` now implements a bounded portable
coordinator for the basic FRL training path: clear the previous rate, check
sink version, advertise source version 1, poll FLT_READY, program FRL rate/FFE
allowance, poll FLT_UPDATE, read and acknowledge four-lane LTP requests, handle
the `0xE` next-FFE and `0xF` lower-rate requests, and stop when all active
lanes report completion. PHY pattern and FFE operations are injected through
`FrlTrainingPhyOps`.

The coordinator deliberately leaves the following to later work: exact
DCN401/HPO FRL PHY pattern encoding, per-lane electrical programming,
cable-ID-based pre-shoot/de-emphasis policy, FRL_START event monitoring,
FEC/DSC enablement, video packet scheduling, and electrical/compliance
validation. The 3-lane path currently parks lane 3 at pattern index zero;
this must be confirmed against the selected DCN401 PHY programming model.

## Upstream references

- [Linux SCDC register definitions](https://github.com/torvalds/linux/blob/master/include/drm/display/drm_scdc.h)
- [Linux SCDC FRL rate definitions](https://github.com/torvalds/linux/blob/master/include/drm/display/drm_scdc_helper.h)
- [AMD Display Core FRL training implementation](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/link/protocols/link_hdmi_frl.c)
- [AMD SCDC/HDMI register definitions](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/dc_hdmi_types.h)
