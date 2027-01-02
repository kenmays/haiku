# DCN 4.0.1 completion audit — Navi 48

Audit date: 2026-12-31
Target: Navi 48 / RDNA4 / DCN 4.0.1
Branch: rdna4/dcn401-hdmi-frl-foundation

## Executive result

**DCN 4.0.1 is not complete.** The branch has a substantial, portable DCN401
AUX implementation and several generic display-protocol components. It does
not yet implement the DCN401 display resource pool, hardware sequencer,
display-pipe programming, clock/power management, physical PHY operations,
or a usable scanout path. The current kernel add-on is probe-only and does not
instantiate the top-level device lifecycle or advertise an accelerant.

This audit distinguishes:
- implemented portable protocol logic;
- implemented Haiku MMIO/lifecycle adapters not yet wired into the driver;
- missing DCN401 hardware blocks and OS integration;
- required tests before hardware enablement.

## What exists today

### DCN401 AUX / DDC transport — partial implementation

Implemented:
- Verified AUX0–AUX3 generated register-index maps and field masks from the
  Linux DCN 4.1.0 generated register headers.
- Checked register-index/base-index to BAR byte-offset translation, with
  alignment and aperture bounds checks.
- AUX software engine ownership, reset/enable handshake, status acknowledgement,
  FIFO programming, GO, bounded completion polling, HPD-low/timeout/invalid
  reply detection, payload extraction and abort/reset cleanup.
- A bounded backend and backend-neutral native AUX / I2C-over-AUX protocol.
- E-EDID block acquisition, checksum checking and CTA timing parsing.
- Haiku BAR5 mapping and a composed AUX device wrapper.

Not complete:
- AtomBIOS connector-object and AUX-channel mapping.
- GPIO/pad mux and board-specific AUX pin routing.
- HPD detect, interrupt source/acknowledgement and debounce.
- Live integration into the device driver's ownership/discovery lifecycle.
- Physical AUX/DDC/EDID validation on Navi 48 boards.
- HDMI DDC transport through a real DCN401 I2C engine.

The AUX implementation is a transport foundation; it does not construct or
program a complete display pipeline.

### Protocol and policy foundations

Implemented as portable code:
- DP UHBR10/13.5/20 capability intersection and link training state machine.
- DP FEC sink preparation and post-training enable sequence.
- HDMI Forum capability parsing, SCDC helpers, FRL rate selection and bounded
  FRL training coordinator.
- EDID/CTA parsing and basic mode filtering/order.
- CPU-side 2D renderer and Haiku format/accelerant hook adapters.

Still missing:
- DCN401 DP source-side FEC register programming.
- DCN401 DP/HDMI PHY transmitter programming, lane mapping, swing/pre-emphasis
  and board-specific clocking.
- Real link encoder configuration and stream/packet setup.
- HDMI source-side FEC integration and FRL packet/video scheduling.
- Actual mode validation against DCN401 DML bandwidth and resource constraints.
- Physical training and link stability validation.

## Missing DCN401 hardware implementation

The following is the required DCN401 block-level work, compared with the
upstream Linux Display Core resource pool and sequencer model.

| Subsystem | Required work | Branch status |
|---|---|---|
| DC/DML2 resource pool | Enumerate fused pipes, create resources, caps, callbacks and DML2 options; validate pipe/resource topology | Missing |
| DMCUB/DMUB | Firmware selection/load, mailbox, reset/ready, command transport and lifecycle | Missing |
| DCCG / clock sources | Display clock generation, reference clocks, PLL/DTO setup and safe clock sequencing | Missing |
| HUBBUB / DCHUB | Memory arbitration, watermarks, DET/ROB/VMID configuration and MALL status/control | Missing |
| HUBP | Surface address, tiling/swizzle, format, viewport, rotation, VM and flip programming | Missing |
| DPP | Scaling, pixel format, color conversion, degamma/gamma and per-pipe processing | Missing |
| MPC | Plane composition, blending, MPCC routing and output composition | Missing |
| OPP | Output pixel processing, output format, dithering and stream output configuration | Missing |
| Timing Generator | Timing totals, sync, blanking, enable/disable and vblank status | Missing |
| HPO / DP encoders | DP 2.x link encoder, stream encoder, lane mapping, training patterns and stream enable | Missing |
| HDMI encoder | TMDS/FRL encoder configuration, scrambling, packetization and stream enable | Missing |
| PHY | DCN401-specific PHY/PLL power, lane control, signal levels and training operations | Missing |
| DSC | DCN401 DSC capability, resource allocation, PPS programming and validation | Missing |
| Audio | Display audio engine, clocking, infoframes/packets and audio interrupt handling | Missing |
| IRQ | HPD, vblank, page-flip, AUX, DMCUB and error interrupt lifecycle | Missing |
| BIOS/object layer | AtomBIOS object table parsing for connectors, encoders, HPD, I2C/AUX, GPIO and board routing | Missing |
| Scanout | Framebuffer object mapping, HUBP programming, modeset/commit, flip/fence and teardown | Missing |

The table is deliberately conservative: protocol-level capability parsing is
not counted as hardware block implementation, and a register map is not
counted as a programmed hardware block.

## Critical implementation sequence

### Gate 1 — Live device lifecycle and trusted discovery

1. Instantiate `HaikuRdna4Device` from the probe driver's device node.
2. Reserve the PCI function and map BAR5 only after exclusive ownership.
3. Connect the real TMR reservation provider, IP Discovery acquisition and
   discovered DCN/MP0 register bases.
4. Keep a single device-owned lifecycle object and serialize all teardown.
5. Integrate the AUX wrapper only after the board's connector/AUX mapping is
   known.

Acceptance: repeated open/close, failed initialization, partial rollback,
and hot-unplug tests leave no PCI decode, mapping, TMR reservation, semaphore
or AUX ownership leak.

### Gate 2 — DCN401 firmware and core bring-up

1. Implement firmware provider and exact DMCUB firmware selection for the
   Navi48/DCN401 IP revision.
2. Validate firmware metadata and signature/authenticity policy separately
   from structural parsing.
3. Implement DMCUB/DMUB reset, load, ready polling, mailbox and command
   transport, with bounded timeouts and reset recovery.
4. Implement DCN401 resource construction from discovered/fused resources.
5. Establish clocks, power domains, DCCG, HUBBUB and display interrupt routing.

Acceptance: DMCUB ready and stable resource inventory, without enabling a
connector or scanout.

### Gate 3 — Single-display TMDS baseline

1. Parse AtomBIOS connector/encoder/HPD/DDC routing.
2. Implement one known HDMI/TMDS output with DDC, EDID and source PHY/encoder.
3. Construct and validate a single HUBP-DPP-MPC-OPP-TG pipeline.
4. Program a conservative framebuffer format and timing.
5. Add modeset rollback, vblank and page-flip completion.

Acceptance: reliable 2D desktop scanout, mode changes and suspend/resume on
a named Navi48 board. Do not begin with FRL or multi-monitor.

### Gate 4 — DP 2.1b and HDMI 2.1b high-rate modes

1. Implement DCN401 PHY and HPO/stream encoder operations.
2. Integrate DP TPS1/TPS2/TPS2_CDS training, FEC hardware and UHBR rates.
3. Integrate HDMI FRL PHY training, FEC and packet/video scheduling.
4. Keep safe TMDS/DP HBR fallback paths and rollback after every failure.
5. Add DSC only after uncompressed links and resource allocation are stable.

Acceptance: capture link status, PHY settings, FEC counters and mode stability
across each supported rate on real sink/cable combinations.

### Gate 5 — Production features

Add multi-plane composition, scaling, color management, audio, VRR, MST,
PSR, suspend/resume, power management and multiple displays only after the
single-display path is reliable.

## Test and validation gaps

Portable tests currently cover AUX transaction handling, AUX register
translation, DP/HDMI protocol state machines, EDID parsing, basic mode policy,
CPU rendering, and the backend-neutral DCN401 modeset transaction coordinator
(including forward-stage failure and reverse-order rollback injection). These
tests do not prove the hardware register sequences or physical signal
integrity.

Add:
- DCN401 register-field tests for every HUBP/DPP/MPC/OPP/TG/DCCG/HUBBUB block.
- DML2 mode-validation tests against upstream vectors for clock, bandwidth,
  pipe splitting, ODM, DSC and watermark decisions.
- DMCUB firmware and mailbox fault-injection tests.
- Resource-pool tests for fused-off pipes and partial construction rollback.
- Hardware-integrated modeset tests: disable, allocate, validate, program,
  enable, rollback and teardown. The existing portable coordinator tests do
  not exercise DCN401 registers, DMCUB or real resource allocations.
- HPD/AUX/DDC and EDID tests with disconnect and timeout injection.
- DP/HDMI PHY training tests with lane mapping, FFE and FEC failure injection.
- Suspend/resume, hot-unplug, repeated modeset and multi-display stress tests.
- Full Haiku build and runtime tests on real Navi48 hardware.

Upstream DC validation itself includes repeated display configuration changes,
VRR, PSR, MPO, more than two displays, suspend/resume and MST. Haiku should
adopt the applicable validation categories rather than treating protocol unit
tests as a substitute for display validation.

## Regression watch

A December 2026 report describes a DCN 4.0.1 panic in Linux 7.3.9 involving
DML2 phantom-plane programming after a failed allocation path. The reported
root cause is not confirmed. When DML2 and phantom/SubVP paths are ported,
ensure failed plane/stream allocation is transactional and that cleanup
removes partially constructed phantom streams. Add a regression test for
allocation failure followed by a second mode validation. Do not reproduce
the suspected failure mechanism as an established fact.

## Naming and register-map caution

Linux source uses the DCN401 resource directory while generated register
headers are named `dcn_4_1_0_*`. Keep the hardware IP version, generated
register-header naming and ASIC/board identity separate in code and docs.
Register indices from generated headers are not byte offsets; use the exact
IP-discovery segment base and the documented register-index translation.

## Completion definition

Do not label DCN 4.0.1 complete until:
- the full resource pool and hardware sequencer exist;
- DMCUB, clocks, memory hub, pipe/plane blocks, encoders and PHYs are initialized;
- a real framebuffer is scanned out through a validated display pipeline;
- DP and HDMI protocols are integrated with the actual PHY/encoder hardware;
- all cleanup and recovery paths are tested;
- full Haiku build, runtime and physical Navi48 validation have passed.

## References

- Linux Display Core architecture and validation:
  https://docs.kernel.org/gpu/amdgpu/display/index.html
- Linux DCN401 resource construction:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c
- Linux DCN401 hardware sequencer:
  https://github.com/torvalds/linux/tree/master/drivers/gpu/drm/amd/display/dc/hwss/dcn401
- Linux AMDGPU Display Manager / DCN401 DMCUB firmware declaration:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm.c
- DCN pipeline architecture:
  https://docs.kernel.org/gpu/amdgpu/display/dcn-overview.html
- DCN401 MALL status readback example:
  https://www.mail-archive.com/amd-gfx%40lists.freedesktop.org/msg146784.html
- DCN401 DML2 phantom-plane regression report (unconfirmed cause):
  https://lore-kernel.gnuweeb.org/stable/abbb5d75-a29a-4357-879a-0125d6ede176%40daluzduque.be/
