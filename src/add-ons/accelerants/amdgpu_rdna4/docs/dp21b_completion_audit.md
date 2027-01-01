# DisplayPort 2.1b / Navi48 completion audit

Reviewed: 2027-01-01
Target: Navi48 / gfx1201 / DCN 4.0.1, initially PCI ID 1002:7550.
Reference baseline: Linux AMD Display Core and DRM DP helpers; VESA DP 2.1b.

## What exists in the Haiku branch

The current `display/dp21` directory contains portable components for:

- AUX protocol transactions and a DCN401 AUX MMIO transaction engine.
- UHBR10, UHBR13.5 and UHBR20 capability-mask decoding.
- Intersection of sink, cable and source rate masks.
- Basic lane/rate selection using 128b/132b line coding.
- UHBR status decoding, per-lane TX FFE request extraction, and TPS1/TPS2/TPS2_CDS phase sequencing.
- Sink/source FEC-ready and FEC-enable coordination.
- I2C-over-AUX, E-EDID, EDID/CTA parsing and mode filtering.

These are portable components and injected interfaces. They do not establish that Navi48 source PHY registers are programmed, that any connector is routed to the expected AUX/link encoder/PHY, or that a physical link trains.

## Interval semantics audit (no code change)

Linux exposes two related DP 2.x interval helpers with different contracts:

- `drm_dp_128b132b_read_aux_rd_interval()` returns `(masked_value + 1) * unit`, where bit 7 selects a 1 ms or 2 ms unit. Thus raw 0x80 yields 1 ms. Haiku's `DecodeDp21TrainingAuxIntervalUs()` currently implements this generic interval-reader contract; its existing 0x80 -> 1 ms test is correct.
- `drm_dp_read_channel_eq_delay()` uses a separate channel-equalization delay decoder. For the DPRX path it masks the unit bit and maps the zero interval code to 400 microseconds; it also has enumerated 4/8/12/16/32/64 ms values. The fixed UHBR clock-recovery delay is 100 microseconds.

An attempted change to make Haiku's generic reader return 400 microseconds for 0x80 was reverted after this distinction was confirmed. No behavior change remains. The future training integration must choose the correct contract and should use separate, explicitly named helpers for generic interval reading, DPRX channel-EQ delay, LTTPR channel-EQ delay, and clock recovery. Do not conflate them.

## Navi48 source-capability audit

The AtomBIOS `atom_encoder_caps_record` carries a 32-bit `encodercaps` field.
The upstream definitions identify these relevant bits:

- `0x10`: DP 2 capability.
- `0x20`: board-qualified UHBR10.
- `0x40`: board-qualified UHBR13.5.
- `0x80`: board-qualified UHBR20.
- `0x100`: USB-C connector.

The branch now has `DecodeDp21SourceCapabilities()` in `dp21_caps.cpp`.
It decodes these flags, requires the DP2 qualification bit before accepting
any UHBR board-rate bits, and intersects the result with a separately
provided validated PHY-rate mask. Tests cover UHBR flags without DP2, board
capability exceeding the PHY mask, and a zero PHY mask.

This is only a pure decoding boundary. No ATOMBIOS object-table parser
currently supplies a validated per-connector encoder record to it. The IP
Discovery parser identifies the DCN display IP and register bases, but it
does not establish a complete connector-to-link-encoder/PHY routing model or
a validated UHBR PHY capability mask. The source-PHY mask must not be
fabricated from PCI ID, sink DPCD, or a DP2 board flag.

Do not assume a separate IP Discovery entry for each PHY without confirming
the exact Navi48 topology. The next porting step is to identify the matching
DCN401 register definitions, link-encoder instances, PHY instances, and
AtomBIOS object-table relationships from the pinned AMD Display Core source
and actual Navi48 board data.

## Important protocol and implementation boundaries

### DP 2.1b is not synonymous with UHBR20

VESA's DP 2.1b update adds the DP80LL low-loss active-cable specification for UHBR20 operation over longer active cables, alongside adopted errata and clarifications. The DP 2.1b label alone does not prove a source, sink, connector, retimer, or cable supports UHBR20. The driver must derive rates from actual source encoder/PHY capability, sink DPCD, board connector/encoder capabilities, and any applicable cable/retimer information. Do not infer DP80LL operation from a marketing version string.

### Source and board capability must gate rate selection

The portable decoder accepts a caller-supplied source rate mask, which is the right abstraction boundary. The missing production input is a trusted Navi48 board capability record populated from validated ATOMBIOS encoder capability records and the matching DCN401 link encoder/PHY/IP configuration. Connector-specific limits, lane mapping, polarity, USB-C mux/Alt Mode, retimers and redrivers must be applied before advertising a rate.

### UHBR training helper is not a complete link-training engine

The current `Dp21UhbrTrainingOps` interface can set a generic pattern, set a lane FFE preset and read a status window. It does not yet express or implement:

- DPCD link-rate/lane-count/coding configuration and source-side rate/lane setup.
- Separate source PHY operations for each lane, FFE range validation, preset support and board/PHY-specific translation.
- LTTPR discovery, transparent/non-transparent mode, repeater-specific capability/status windows and per-repeater training.
- Distinct per-phase timing policy for DPRX and repeaters, including the fixed UHBR clock-recovery delay and capability-derived channel-EQ delay.
- Full AUX DEFER/retry policy tied to the hardware engine, HPD cancellation, and an overall transaction deadline.
- Rate fallback and lane-count fallback orchestration, with cleanup of both sink and source state after every failure.
- Post-training link-status monitoring, retraining, link-loss recovery and unplug races.

The helper's attempt count is bounded, but the production driver still needs an overall time budget and must validate every FFE request against the actual transmitter's legal presets before programming it.

### FEC and bandwidth accounting

FEC coordination exists as a separate sink/source state machine. The Navi48 source FEC implementation is not connected. Before using selected link capacity for mode validation, the driver must use the exact DP 2.x effective data efficiency and account for FEC, transport framing, audio/secondary-data packets, DSC and stream allocation. The current line-coded capacity helper is an intermediate arithmetic value, not a guaranteed usable video payload.

FEC must be configured and enabled in the exact protocol order for the selected link mode. A successful fake AUX test is not evidence that the DCN401 source FEC encoder or sink decoder works on a physical link.

### DCN401 hardware path

The AUX register-index transaction engine exists, but production initialization still needs:

- Correct Navi48 IP Discovery base-address population and BAR mapping.
- Board-specific AtomBIOS connector-to-AUX/link-encoder/PHY mapping.
- GPIO/pad mux and HPD routing/interrupt/debounce.
- Real DCN401 link encoder and PHY programming for UHBR, including lane map/polarity and transmitter FFE controls.
- DCCG/clock and display-resource dependencies, DMUB/DMCUB initialization and required BIOS services.
- Source FEC registers and error counters.
- Real monitor/cable/retimer training captures and compliance testing.

No guessed register offsets or neighboring-generation PHY sequences may be used.

## Ordered implementation plan

1. **Lock protocol semantics with tests:** audit DPCD capability and status fields against Linux DRM helpers and the licensed DP 2.1b specification; cover all supported interval values, invalid values, FFE requests, lane counts and failure cleanup.
2. **Source capability and connector model:** parse validated board/ATOMBIOS encoder capability records and IP Discovery; produce a per-connector capability object that gates UHBR rate, lane count, PHY and cable path.
3. **AUX/HPD integration:** finish platform mapping, AUX ownership/locking, HPD interrupt/debounce, cancellation and bounded native/I2C AUX retries.
4. **UHBR training orchestration:** add link configuration, source/sink setup, LTTPR support, phase-specific delay, FFE validation, bounded retries, fallback and complete rollback.
5. **DCN401 PHY/link encoder port:** port only matching DCN401/Navi48 register definitions and initialization sequences from pinned AMD Display Core sources; add fake-MMIO tests for sequencing and bounds.
6. **FEC and payload calculation:** implement source FEC and monitoring; make mode validation use standards-correct effective bandwidth and account for DSC/transport overhead.
7. **Accelerant modeset path:** connect EDID, mode validation, transactional modeset, stream encoder, scanout and vblank; retain conservative HBR fallback.
8. **Hardware qualification:** cold boot, hotplug, repeated training, all supported rates/lane counts, cable/retimer combinations, fallback, unplug during AUX/training, link loss, suspend/resume and long-duration scanout. Capture board IDs, revisions, DPCD, AUX traces, PHY settings, FEC status and mode results.

## First practical milestone

Deliver stable single-monitor DP output using a conservative supported rate first, then enable UHBR10, UHBR13.5 and UHBR20 only when the complete source/sink/board path is qualified. DP 2.1b cable support and UHBR capability should be reported separately; a driver should never advertise a rate solely because the sink reports it.

## References

- VESA DisplayPort FAQ: DP 2.1b is the current standard and is backward compatible; certification requirements and feature claims are distinct from a blanket UHBR20 guarantee.
- VESA DP 2.1b announcement: DP80LL is the long-reach active-cable addition.
- Linux `drivers/gpu/drm/display/drm_dp_helper.c`: 128b/132b channel-EQ delay handling, UHBR status helpers and link-rate conversions.
- Linux `drivers/gpu/drm/amd/display/dc/dc_dp_types.h`: UHBR link-rate constants.
- Linux `drivers/gpu/drm/amd/include/atomfirmware.h`: board encoder capability flags for DP2/UHBR10/UHBR13.5/UHBR20.
