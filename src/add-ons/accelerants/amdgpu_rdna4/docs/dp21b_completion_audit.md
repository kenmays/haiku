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


## DCN401 link encoder / AUX / HPD topology audit

Reference source pinned for this audit: Linux kernel commit
`b82f0759346617b2cb84d8cc2d4a179795d4efd0`, specifically
`drivers/gpu/drm/amd/display/dc/resource/dcn401/dcn401_resource.c`.
This is a software reference baseline, not proof that every Navi48 board has
the same connector wiring.

The DCN401 resource code provides the following verified facts:

- The link-encoder register array has four instances, initialized with
  `LE_DCN401_REG_LIST_RI(0..3)`, and the link-encoder constructor indexes it
  with `enc_init_data->transmitter`.
- AUX and HPD register arrays are each *declared* with five slots, but the
  pinned `dcn401_link_encoder_create()` initializes only slots 0..3. The
  fifth slot remains zero-initialized. The constructor's HPD bounds check
  uses the declared array size (five), which is not sufficient evidence that
  slot 4 is a usable hardware source. Haiku therefore treats only four
  initialized AUX/HPD slots as usable until a fifth register block is
  explicitly initialized and qualified.
- The constructor indexes AUX registers with
  `enc_init_data->channel - 1` and HPD registers with
  `enc_init_data->hpd_source`. These are three independent selectors:
  transmitter, AUX channel, and HPD source.
- The DCN401 GPIO factory declares five HPD GPIO pins, but the link-encoder
  register construction initializes only four HPD register slots. The
  AtomBIOS UID-to-source conversion is `UID - 1`; Haiku must additionally
  reject UID 5 until the fifth DCN401 HPD register block is actually mapped.
- The DCN401 resource pool creates AUX and hardware-I2C engines in a loop
  over `res_cap->num_ddc`. The reference AUX engine constructor receives
  an instance index and binds it to the matching AUX register structure.
- The generic DCN401 encoder feature declaration advertises HBR2, HBR3,
  TPS3, TPS4 and FEC. It does not declare UHBR10/13.5/20 in this feature
  structure. This is a limitation of this reference software declaration;
  it is not proof that the Navi48 silicon or a particular board PHY cannot
  support UHBR when initialized through a different implementation.
- The DCN401 pixel-clock parameter builder explicitly leaves UHBR symbol
  clock calculation as a TODO and assigns the legacy `LINK_RATE_LOW`
  reference symbol clock. This must be corrected before treating UHBR
  clock programming as implemented.

ATOMBIOS object-table routing is a separate source of topology. Linux
`bios_parser2.c` resolves a connector or generic object through the
display-path entry's `display_objid`, and resolves an encoder through
`encoderobjid`. The parser also notes that display-path entries can exist
without a connector encoder (encoder object ID zero). Therefore, parsing a
connector list by counting every display-path record, or pairing entries
solely by array position, is incorrect. The board's object table must be
validated for its supported revision and every connector path must be
resolved by object ID.

### Haiku implementation consequences

1. Introduce a validated per-connector routing record with distinct
   `transmitterIndex`, `auxChannel`, and `hpdSource` fields. Do not
   collapse these into one `linkIndex`.
2. Validate transmitter and HPD against the actual DCN401 register-array
   bounds; validate AUX channel as a one-based value before subtracting one.
   Keep the resource-pool AUX engine index zero-based and convert only at a
   clearly named boundary.
3. Build the record from the ATOMBIOS display-path and encoder capability
   object relationships. Preserve object IDs and table revision in the
   parsed result so malformed or ambiguous paths fail closed.
4. Keep connector path resolution independent from IP Discovery. IP
   Discovery provides register base resources; ATOMBIOS provides board
   object topology. Neither alone supplies the complete route.
5. Do not populate UHBR support from the generic DCN401 feature declaration.
   The present upstream declaration is HBR-only at this abstraction layer,
   and its symbol-clock TODO is a direct blocker for UHBR integration.
6. Until the real Navi48 PHY/transmitter implementation and board records are
   verified, keep the validated source PHY rate mask empty. HBR fallback is
   the only permitted operational target after its own register path is
   qualified.

### Remaining evidence required before coding the hardware route

- Exact ATOMBIOS object-table revision and connector paths from the target
  Navi48 board VBIOS image.
- The matching `encoderobjid` and `display_objid` relationships, encoder
  capability record, transmitter object information and any connector
  adjustments.
- The exact DCN401 transmitter register block and PHY/PCS relationship,
  including whether the PHY is external to the DCN IP base resource.
- Board lane mapping, polarity, AUX routing, HPD GPIO/pad mapping and any
  USB-C mux, retimer or redriver configuration.
- Matching generated register headers and the correct source-PHY sequence;
  do not infer them from the generic four-entry link-encoder array.



## Object-ID routing resolver implementation (portable boundary)

The branch now contains a portable resolver in
`kernel/atombios_topology.h/.cpp` and a focused test in
`tests/atombios_topology_test.cpp`.

The resolver consumes normalized display-path records and *already
validated internal-encoder route records*. It does not pretend to be the
raw ATOMBIOS parser.

It also rejects zero `encoderobjid` paths. Linux's BIOS parser treats those
as non-connector/generic display paths when enumerating connectors; they
must not become synthetic connector routes. Runtime transmitter, AUX, and
HPD counts are explicit inputs, because the static DCN401 register arrays
are maxima and the actual AUX engine count comes from the resource pool.
 It resolves a connector by its 16-bit object ID, checks
for duplicate connector paths and duplicate encoder mappings, and selects
exactly one internal encoder from the path's first and optional second
encoder object IDs. It rejects no-route and ambiguous-route cases.

The resolver now also requires explicit runtime resource-pool limits.
The four-entry register arrays are only static maxima: the actual AUX engine
count is created from `res_cap->num_ddc`, so an AUX channel must be rejected
when it exceeds the configured engine count even if it is within the static
array bound. The same explicit-limit check applies to transmitter and HPD
resource counts. The resolver fails closed on zero or out-of-range resource
limits.

The resolved record preserves independent selectors:
- transmitter index: zero-based, valid range 0..3 for the pinned DCN401
  resource implementation;
- AUX channel: one-based, valid range 1..4, because the DCN401 constructor
  indexes the AUX register array using `channel - 1`;
- HPD source: zero-based, valid range 0..3.

The test fixture deliberately shuffles connector path order, models an
external first encoder with an internal second encoder, tests the maximum
valid indices, and checks missing, duplicate, ambiguous, null, and
out-of-range cases. The test source and standalone runner
`tests/run_atombios_topology_test.sh` have been committed. The resolver and
fixture were compiled and executed in a local host-side C++17 check with
`-Wall -Wextra -Werror`; all assertions passed. This is a portable unit test, not a full Haiku kernel build or physical
hardware validation. The portable-display workflow now includes this test;
workflow run 53209489699 completed successfully for commit
`98cf0bec6580ca2acaeba5ca423ba5a971dc1f0e`. That run also passed the other
portable display, discovery, accelerant, and firmware verifier steps.

### Version and record-offset qualification

The current AMD header defines both `atom_display_object_path_v2` and
`atom_display_object_path_v3`. The v2 record has first and second encoder
object IDs plus separate display/encoder/external-encoder record offsets.
The v3 record has a different layout, does not carry the v2 external encoder
fields, and includes USB-C-specific reserved fields. The normalized
`AtomDisplayPath` now preserves the path-layout version and all applicable
record offsets; a v3 path must normalize its absent second encoder and
external-encoder record offset to zero. A raw parser must select its layout
from the validated display-object-info table revision, not by guessing from
record size.

There is an additional firmware compatibility trap: the Linux Display Core
parser conditionally returns `BP_RESULT_NORECORD` for encoder capability
records when the object-info table minor revision is 5 under
`CONFIG_DRM_AMD_DC_FP`. Haiku must treat that as "capability record
unavailable", not as all-zero board capability and not as permission to
reuse a record from another path. The parser must keep capability-record
availability separate from the decoded capability bitmask.

### Raw ATOMBIOS parser status

The branch now has a bounded display-object-info table parser in
`kernel/atom_object_info.h/.cpp`. It supports:

- Table revision 1.4 with the 16-byte `atom_display_object_path_v2` layout.
- Table revision 1.5 with the 16-byte `atom_display_object_path_v3` layout.
- Bounds-checked table header, declared table size, path count, path-array
  extent, object IDs, and table-relative record offsets.
- Normalization of v2/v3 paths into `AtomDisplayPath`, preserving table
  revision and record offsets. v3 correctly has no second encoder ID or
  encoder record offsets.
- Failure on unsupported table revisions, malformed v2 second-encoder
  relationships, zero display object IDs, truncated path arrays, and
  record offsets outside the record area.

The object-info parser tests build synthetic v1.4 and v1.5 tables and verify
that parsed connector paths feed the object-ID route resolver while generic
paths remain non-routable. Workflow run `53209784730` completed successfully for commit
`d0c97c411144c72819ae70b9f4cf0b58db57cb0b`; both the parser and independent
connector-routing test steps passed. This is host-side portable validation,
not a full Haiku kernel build or physical Navi48 test.

### Object-record decoding status

The branch now includes a bounded record-list walker and typed decoders in
`kernel/atom_object_info.cpp`:

- `ATOM_I2C_RECORD`: returns the raw I2C ID and slave address.
- `ATOM_HPD_INT_RECORD`: returns the raw HPD GPIO pin ID and plugged-state
  value.
- `ATOM_CONNECTOR_HPDPIN_LUT_RECORD` and
  `ATOM_CONNECTOR_AUXDDC_LUT_RECORD`: returns the fixed eight-entry LUTs.
  These are optional external-display/OPM mapping records; they must not be
  mistaken for the ordinary per-connector HPD and I2C records.
- `ATOM_ENCODER_CAP_RECORD`: decodes the 32-bit encoder capability flags
  from the v1.4 path's first or second encoder record. For v1.5/v3 paths the
  capability record is explicitly reported unavailable.

The record walker validates the record-list start, each two-byte header,
minimum record size, record extent, terminator and a bounded maximum record
count. Tests cover successful direct I2C/HPD decoding, optional LUT decoding,
both encoder records, missing records, undersized records and invalid record
sizes.

The branch also now has a bounded GPIO pin LUT v2.1 parser in
`kernel/atom_gpio_pin_lut.h/.cpp`. It validates the table revision, declared
size, complete eight-byte assignment array, register index, and bit shifts;
lookup rejects missing or duplicate GPIO IDs. The same lookup can resolve
the HPD record's pin ID or the connector's raw I2C ID to its GPIO assignment.
The parser intentionally supports only the modern v2.1 eight-byte layout;
other revisions fail closed.

Workflow run `53210655261` completed successfully for commit
`60633d4838ee9c09ae0032dd1ef2608881136549`; connector routing,
object-info/record decoding, GPIO pin LUT lookup, and encoder object-ID
mapping tests all passed, along with the other portable display and firmware
verifier steps. This is host-side portable validation, not a full Haiku
kernel build or physical Navi48 test.

The remaining BIOS mapping work is substantial: connect the GPIO assignment
to Haiku's GPIO/interrupt service and derive the actual HPD interrupt source; resolve the internal encoder object to the DCN401 transmitter
index using validated object-table data; handle external-display connection
information/OPM paths; and reconcile the result with actual board lane
mapping, polarity, mux and retimer data. The I2C record decoder is now paired with `DecodeAtomI2cIdConfig()`,
which separates the ATOMBIOS hardware-capable bit, hardware-engine ID and
line mux from the opaque software-I2C ID. This follows the documented
ATOMBIOS bit layout; it still does not infer that a BIOS I2C engine index is
identical to a DCN401 AUX channel. The raw I2C ID and HPD pin ID are not
themselves guaranteed to be AUX channel and HPD source indices.

The branch also decodes the 16-bit AtomBIOS graphics object ID and maps
internal UNIPHY encoder IDs to the DCN401 transmitter register-array indices:
UNIPHY A/B -> 0/1 and UNIPHY1 C/D -> 2/3. Internal UNIPHY2 E/F and UNIPHY3 G
are recognized but rejected as unsupported by the four-entry DCN401 link
encoder arrays. This follows the Linux object-ID and transmitter mapping;
it deliberately does not fold the wider A-G namespace into a guessed
four-entry mapping.

A path with zero `encoderobjid` remains a generic/non-connector path and is
rejected by the resolver rather than replaced by a guessed index. No target
Navi48 VBIOS image has been supplied or parsed yet.

No target Navi48 VBIOS image has been supplied or parsed yet. The four-entry
DCN401 bounds are static register-array maxima, not a confirmed per-board
connector map; runtime resource-pool counts must also be supplied. This
parser and resolver do not enable UHBR or perform register I/O.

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


### Integrated ATOMBIOS connector route-input stage

The branch now includes `kernel/atom_connector_route.h/.cpp` and
`tests/atom_connector_route_test.cpp`. This is the first composition layer
that consumes the normalized display path, its typed I2C and HPD records,
the internal encoder object ID, and the parsed GPIO pin LUT together.

The builder resolves only the internal UNIPHY A-D transmitter mappings,
rejects unsupported E/F/G mappings and ambiguous internal encoders, and
checks the ATOMBIOS I2C line-mux value against the caller's validated runtime
AUX-engine count. It preserves the line mux as a zero-based AUX instance and
also emits the one-based DCN401 encoder channel (line mux + 1), matching the
DCN401 constructor's `channel - 1` AUX register-array indexing. It resolves
the connector I2C ID and HPD pin ID to their separate GPIO LUT assignments.
Missing GPIO entries and out-of-range AUX instances fail closed.

The HPD GPIO LUT assignment and DCN HPD source remain separate fields, but
the source selector is now derived using the explicit Linux Display Core
mapping in the pinned `link_factory.c`: `hpd_source = hpd_int_gpio_uid - 1`.
The builder rejects UID zero and values outside the validated runtime HPD
resource count, then retains the GPIO register assignment for physical pin
handling. This mapping supplies the DCN selector; it does not implement the
Haiku GPIO/pad access, interrupt registration, debounce, or hotplug event
delivery. Actual board VBIOS and lane/mux/retimer data are also still required.

The Linux Display Core reference behavior used here is pinned by the source
implementation: `bios_parser2.c` extracts `i2c_id & I2C_HW_LANE_MUX` as the
AUX line selector in `bios_parser_get_connector_aux_info()`, while the
separate `get_gpio_i2c_info()` path matches the I2C ID fields to a GPIO LUT
assignment. `link_ddc.c` stores the AUX instance separately from the GPIO
DDC object, and `dcn401_resource.c` indexes its link-encoder AUX register
array with `channel - 1`. `bios_parser2.c` returns the HPD GPIO UID, and
`link_factory.c` maps it to the DCN HPD source by subtracting one when no
GPIO-backed HPD source has already been resolved. References: Linux Display
Core `bios_parser2.c`, `link_factory.c`, `link_ddc.c`, and DCN401
resource construction.

A new portable test covers successful composition, one-based AUX conversion,
invalid runtime AUX count, missing I2C/HPD GPIO assignments, unsupported
transmitter object IDs, and generic paths. The CI workflow now builds and
runs this test with `-Wall -Wextra -Werror`. Workflow run `53214154259` completed successfully for commit
`797ccb83d0caa837a239f3bcb17bdae68c0ea50d`. The integrated route-input
step passed, as did the other portable display, discovery, accelerant, and
firmware verifier steps. This is host-side CI validation, not a full Haiku
kernel build or physical Navi48 route validation.


The integrated builder was tightened after pinning the exact Linux
reference commit `b82f0759346617b2cb84d8cc2d4a179795d4efd0`: the BIOS HPD
UID is now converted to a zero-based DCN HPD source using the upstream
`hpd_int_gpio_uid - 1` rule, with a nonzero check and runtime resource bound.
The corresponding GPIO LUT assignment is still retained independently for
pin register access. The test now checks both the conversion and out-of-range
HPD source rejection. This still does not constitute GPIO interrupt or HPD
hotplug implementation in Haiku.

The initial integrated route-input test exposed a fixture error: the
"missing I2C GPIO" case retained the I2C assignment instead of supplying an
empty lookup table. The fixture was corrected to contain zero assignments;
the subsequent complete portable workflow passed as recorded above.


### DCN401 HPD/AUX initialized-slot qualification

A closer inspection of the pinned `dcn401_resource.c` found a subtle
array-bound trap: `link_enc_aux_regs` and `link_enc_hpd_regs` are declared
as five-element arrays, while the constructor populates only entries 0, 1, 2,
and 3. The HPD constructor guard checks `ARRAY_SIZE(link_enc_hpd_regs)`,
which would allow source index 4 to reach a zero-initialized fifth slot. The
DCN401 GPIO factory separately advertises five HPD GPIO pins. Haiku's
route-input builder deliberately accepts only a runtime initialized HPD
resource count of four and rejects an AtomBIOS HPD UID of five rather than
following the looser array-size guard into an uninitialized register block.
The AUX arrays have the same declared-five/initialized-four pattern, and the
actual AUX engine count remains controlled by `res_cap->num_ddc` (four in the
pinned DCN401 resource capability data).

This is a source-level safety qualification, not a statement that the fifth
physical HPD pad is absent on every board. A future extension must first
supply and validate the fifth register list and interrupt path.


### DCN401 GPIO register translation stage

The branch now includes `kernel/dcn401_gpio_route.h/.cpp` and
`tests/dcn401_gpio_route_test.cpp`. This layer converts a validated
`AtomConnectorRouteInputs` record into DCN401 logical DDC and HPD register
selectors using the pinned generated register definitions from
`dcn_4_1_0_offset.h` and `dcn_4_1_0_sh_mask.h` at Linux commit
`b82f0759346617b2cb84d8cc2d4a179795d4efd0`.

The mapping uses generated register base selector 2 and preserves the
unbased register indices separately, matching Haiku's existing
`Dcn401AuxMmioWindow::Read32(baseIndex, registerIndex)` contract. DDC line
1..4 maps to `regDC_GPIO_DDC1_A` through `regDC_GPIO_DDC4_A` indices
`0x28d1, 0x28d5, 0x28d9, 0x28dd`. The common DDC data and clock masks are
`0x100` and `0x1`. HPD sources 0..3 use `regDC_GPIO_HPD_A` index
`0x28f5` and masks `0x1, 0x100, 0x10000, 0x01000000` respectively. For
both pin types, the derived Y, enable and mask register indices are
`A+2`, `A+1` and `A-1`, matching the DCN401 GPIO translator. Linux's
generated `REG()` macro expands base selector 2 using
`DCN_BASE__INST0_SEG2 = 0x34c0`; Haiku must use the matching discovered
segment-2 base from its IP Discovery register-offset array rather than
hard-code that Linux macro value as a BAR offset.

The result deliberately carries `baseIndex` and the unbased
`registerIndex`, not byte MMIO offsets or the pre-expanded Linux absolute
index. The existing Haiku MMIO window's conversion is
`(dcnRegOffsets[baseIndex] + registerIndex) * 4`, with bounds checking and
memory barriers. This commit does not write hardware registers, configure
pad muxes, or install interrupts.

The AtomBIOS GPIO LUT's `dataARegIndex` and bit-shift fields remain preserved
as separate firmware metadata. Linux's pinned BIOS parser extracts the
clock register index and shift but leaves the enable/Y register lookup as a
TODO; the DCN401 GPIO translator instead constructs logical DDC/HPD pin
registers from its generated register definitions. Haiku therefore does not
reinterpret a BIOS `dataARegIndex` as an MMIO byte offset or assume it is the
same address namespace as the DCN401 generated `REG()` index.

A further DCN401 edge case is confirmed in `gpio/dcn401/hw_factory_dcn401.c`:
the factory advertises five HPD pins, but its `hpd_regs[]` array initializes
only HPD1 through HPD4; HPD5 is commented out. The GPIO translator knows an
HPD5 mask, but the factory register array does not provide a corresponding
pin object. The portable mapper therefore accepts only HPD sources 0..3.
The tests cover all four DDC mappings, the HPD1..4 masks, invalid AUX line 5,
invalid HPD source 4, and mismatched BIOS GPIO identities.

The direct `BuildDcn401ConnectorRouteFromAtomBios()` entry point was also
added. It selects a connector by ATOMBIOS object ID, rejects duplicate paths,
validates runtime transmitter/AUX/HPD counts, composes the typed BIOS route,
and returns a `Dcn401ConnectorRoute` without callers having to manually
construct the intermediate encoder-route array. The intermediate record
now preserves the complete I2C ID decode (hardware-capable flag, engine ID,
line mux, and raw ID), not just the line mux.


### UHBR timing-contract and FFE validation hardening

The generic DPCD 0x2216 AUX interval helper now matches Linux DRM's
`drm_dp_128b132b_read_aux_rd_interval()`: mask to seven bits, select a 1ms
or 2ms unit from bit 7, then multiply `(value + 1)`. Thus raw `0x00` is
2ms and raw `0x80` is 1ms. This is distinct from DPRX channel-EQ delay.

A separate `DecodeDp21ChannelEqDelayUs()` models the UHBR DPRX channel-EQ
delay table: code 0 is 400us, then codes 1..6 map to 4, 8, 12, 16, 32 and
64ms. Unsupported codes fail closed. Tests cover both units, upper generic
interval values, all seven channel-EQ codes, invalid code 7 and null output.

The training operations interface now requires the source PHY backend to
approve every sink-requested per-lane FFE preset before programming it.
Unsupported requests return `FfePresetUnsupported`, and the normal cleanup
path disables the training pattern. Tests verify that rejected requests do
not result in FFE writes and that cleanup still runs. A real Navi48 PHY
backend must implement this query from its validated per-lane preset table;
no source FFE range is claimed by the portable helper.

The GPIO test was expanded to cover all four DDC register indices and all
four initialized HPD masks. It also validates that the AUX zero-based mux,
one-based channel, and decoded I2C ID remain mutually consistent before a
register descriptor is returned.


### DCN401 GPIO pin-operation layer

The branch now contains `kernel/dcn401_gpio_pin.h/.cpp` and
`tests/dcn401_gpio_pin_test.cpp`. This portable layer consumes the
register descriptors above and the existing `Dcn401AuxRegisterIo` interface,
so it uses the same base-index/register-index contract, serialization lock,
and MMIO window as the AUX implementation.

It ports the verified basic AMD GPIO pin semantics for input, output,
fast-output and hardware-controlled modes: input clears EN and sets MASK;
output/fast-output initializes A low and sets MASK; hardware mode clears
MASK; reads sample Y; output writes update A; fast-output writes update EN
with inverted line semantics. Every update is masked read-modify-write so
neighboring GPIO fields are preserved. Open saves the original A/EN/MASK
field values, close restores them, and failed mode changes attempt rollback.

The layer deliberately does not expose interrupt mode, HPD filter timing,
HPD interrupt enable/acknowledge, or hotplug notification. Those require the
DCN401 HPD interrupt register map and Haiku interrupt-service integration,
which are not yet implemented. It also does not implement the DDC-specific
pull-down and AUX pad-mode configuration sequence from AMD's DDC pin
service; a raw GPIO pin object is not yet a complete AUX/DDC controller.
The new test checks field-preserving read-modify-write, input sampling,
fast-output polarity, saved-register restoration, HPD bit masks and invalid
mask rejection. CI now compiles and runs this test with warnings as errors.


### DCN401 HPD interrupt register controller

The branch now includes `kernel/dcn401_hpd_irq.h/.cpp` and
`tests/dcn401_hpd_irq_test.cpp`. The map is based on the pinned
`irq_service_dcn401.c` and generated DCN 4.1.0 register headers. For each
initialized HPD source 0..3, the register base selector is 2; the interrupt
status register is `0x175a + source * 8`, interrupt control is status + 1,
and toggle-filter control is status + 4. Masks are sense-delayed `0x10`,
interrupt enable `0x10000`, W1C acknowledge `0x1`, polarity `0x100`,
connect filter `0xff`, and disconnect filter `0x0ff00000` (shift 20).

The controller can enable/disable the HPD interrupt, read the delayed sense
level, set raw 8-bit connect/disconnect filter counts, and acknowledge/rearm
by preserving the control fields, setting the W1C ACK bit, then toggling
polarity opposite the sampled delayed sense. This mirrors AMD Display Core's
`dal_irq_service_ack_generic()` plus `hpd0_ack()` sequence. Tests cover all
four register maps, field preservation, W1C behavior, polarity rearm, filter
fields and I/O errors.

This is only the DCN-local interrupt register controller. It does not yet
install Haiku's PCI interrupt handler, dispatch the DCN interrupt vector,
map source/context IDs in the kernel ISR, defer hotplug work to a thread,
or notify app_server. The pinned Linux IRQ service has initialized HPD IRQ
entries only for sources 0..3; its source decoder recognizes HPD1..6 context
IDs, but that does not create usable register entries for HPD5/6. The Haiku
path remains bounded to four sources until additional initialized hardware
register and interrupt resources are proven.


### UHBR training sequence and sink AUX adapter

The UHBR training state machine has been reworked against the pinned Linux
Intel DisplayPort training implementation and DRM DPCD definitions. It no
longer invents a repeated TPS1 clock-recovery phase. The implemented order is:

1. Program TPS1 at source and sink.
2. Read DPCD `DP_128B132B_TRAINING_AUX_RD_INTERVAL` (0x2216), read the six-byte
   link status block (0x202), and apply the initial per-lane FFE requests.
3. Program TPS2 and poll per-lane `LANEx_EQ_DONE` using the sink-provided AUX
   interval. Before each subsequent FFE update, refresh the AUX interval and
   program source PHY plus the matching sink lane training-set byte at
   0x103 + lane.
4. Once every lane reports EQ_DONE, wait separately for EQ interlane align;
   FFE updates stop at this boundary.
5. Program TPS2_CDS and poll for per-lane symbol lock, EQ interlane align and
   CDS interlane align.
6. Stop training, using TPS2 as the intermediate pattern on failure, then
   poll `DP_SINK_STATUS` (0x205) until `DP_INTRA_HOP_AUX_REPLY_INDICATION`
   clears, with a 500us poll interval and 500ms upper bound.

The generic training operation contract now distinguishes AUX failures from
source-PHY failures. The new `dp21_training_aux.h/.cpp` adapter combines a
real `DpAuxChannel` with an injected `Dp21UhbrSourcePhyOps` implementation.
It writes TPS1/TPS2/TPS2_CDS/disabled values to DPCD 0x102, writes lane FFE
requests to DPCD 0x103..0x106, reads link status at 0x202, reads the dynamic
AUX interval at 0x2216, and checks the post-training intra-hop indication.
Source PHY programming precedes the matching sink DPCD update, and the
source backend must validate each FFE preset before the training engine uses
it. The adapter does not yet supply a Navi48 PHY implementation.

The state machine bounds lane EQ plus EQ interlane alignment to 450ms, CDS
to 20ms (no LTTPR hops are enabled in this implementation), and limits each
phase to at most 20 polls. The AUX interval and channel-EQ delay decoders
remain separate; the UHBR TPS2 loop uses the dynamic 0x2216 interval, not the
DPRX channel-EQ delay table. Tests cover the pattern values, sink/source
writes, FFE validation, dynamic AUX interval reads, lane EQ independent of
symbol lock, interlane and CDS phases, failure cleanup, intra-hop clear and
timeout, and the overall 450ms budget.

Still outstanding for hardware completion: the Navi48 source PHY backend
must implement validated per-lane FFE programming and UHBR training-pattern
generation; the driver must program the link rate/lane count/128b132b coding
configuration before training; and physical validation must establish
actual PHY/lane routing, sink compatibility, and timing behavior. The
portable adapter and fake AUX tests do not establish a working physical DP
link.


### DCN401 HPO DP source-PHY policy and FFE granularity

The source-PHY reference audit now distinguishes the DCN401 DIO link encoders
from the HPO DP link encoders. The pinned `dcn401_resource.c` declares four
HPO DP link encoders and creates them with `hpo_dp_link_encoder32_construct`.
The HPO link hardware-sequencing path is selected when
`link_res->hpo_dp_link_enc != NULL`; it sets source training patterns through
the HPO encoder and lane settings through its `set_ffe` function.

The pinned DCN31/32 HPO implementation has two critical behaviors:

- Its HPO DP pattern register supports the DP2 training modes TPS1 and TPS2.
  The sink still receives DPCD TPS2_CDS (pattern value 3), while the source
  continues emitting the physical TPS2 training mode during CDS. The new
  `Dcn401HpoDpSourcePhyOps` adapter performs that mapping.
- `dcn31_hpo_dp_link_enc_set_ffe()` sends an ATOMBIOS
  `TRANSMITTER_CONTROL_SET_VOLTAGE_AND_PREEMPASIS` command with the selected
  transmitter, HPD source, HPO engine ID, lane count, link rate and FFE preset.
  `link_hwss_hpo_dp.c` passes `lane_settings[0].FFE_PRESET.raw`, and AMD's
  UHBR training settings set `disallow_per_lane_settings = true`. The HPO
  source operation is therefore link-wide in this reference path, not a
  separately programmable FFE value for each lane.

The generic UHBR training interface was changed to batch the complete lane
preset vector into one operation. The AUX adapter writes the contiguous DPCD
lane-setting bytes in one transaction. The new `Dcn401HpoDpSourcePhyOps`
validates that every active lane requests the same preset before calling its
injected hardware backend; unequal requests are rejected rather than silently
using lane 0's preset for every lane. It also maps the source-side TPS2_CDS
operation to the HPO TPS2 training mode. The route-to-HPO context builder
keeps HPO encoder instance, HPO engine ID, ATOMBIOS encoder object, transmitter
index, HPD source, lane count and pixel rate as distinct fields; it does not
assume the HPO instance equals the internal UNIPHY transmitter index.

The HPO policy adapter and fake-backend tests are implemented. The actual
backend remains outstanding: Haiku still needs an HPO DP register writer for
the generated DCN3.1/3.2 HPO register layout and an ATOMBIOS transmitter-
control command executor for the FFE operation. Until those exist, no actual
Navi48 source FFE or TPS register programming is claimed.

The HPO source adapter now builds a typed
`Dcn401AtomBiosFfeRequest` before handing the operation to the backend. The
request explicitly carries action `SetVoltageAndPreemphasis`, signal
`DisplayPortMst`, raw ATOMBIOS encoder object ID, validated A-D transmitter
index, zero-based HPD source, HPO engine ID, active lane count, link pixel
clock in kHz and common FFE preset. The future ATOMBIOS executor is responsible
for mapping the object ID to the firmware transmitter enum and invoking the
bounded `TRANSMITTER_CONTROL` command table. The portable policy layer does
not pretend that constructing this request is equivalent to executing the
firmware command.


### Portable CI validation for the HPO/UHBR integration

Workflow run `53218023530` completed successfully for code commit
`0bd4a66ab8a522109d29c99317c2b064750a13c7`. It passed the new DP UHBR
AUX training adapter tests, spec-ordered UHBR training tests, DCN401 HPO
DP source-PHY policy tests, HPD interrupt controller tests, GPIO pin tests,
GPIO register translation tests, ATOMBIOS connector route tests, and the
remaining existing portable display/firmware tests. This is host-side
portable validation only; it does not execute the HPO register writer,
ATOMBIOS transmitter-control command table, full Haiku kernel build, or
physical Navi48 link training.


### HPO backend composition boundary

A second layer now composes the HPO policy adapter with an MMIO pattern
writer and a typed ATOMBIOS transmitter-control executor:

- `Dcn401HpoDpPatternWriter` performs locked, masked read-modify-write of
the HPO `DP_DPHY_SYM32_CONTROL.MODE` field. It consumes a per-instance
register map and maps link-active, TPS1 and TPS2 modes without disturbing
unrelated register bits. The mode values and instance register indices are
injected from the generated DCN3.1/3.2 HPO register map; no unverified
four-instance register offsets are hard-coded here.
- `Dcn401HpoDpPhyBackendImpl` delegates source pattern changes to that writer
and FFE commands to a `Dcn401AtomBiosTransmitterControlExecutor`.
- The portable test covers all four injected instance maps, mode selection,
register-field preservation, I/O failures and typed FFE command delegation.

This is a functional backend composition point, not yet a hardware-complete
backend. The production device must supply the correct per-instance HPO
register maps from the generated DCN401 register layout and a bounded
ATOMBIOS command-table executor that implements the transmitter-control
request. Neither is currently wired into the Haiku device initialization.


### HPO backend and FFE vector CI result

The backend composition and source-first FFE guard passed the full portable
workflow in run `53218368097` for commit
`81f6cdde5b3dd152a1e8f1a21f734418defab646`. The test covers the HPO pattern
writer, typed ATOMBIOS request validation and delegation, link-wide FFE
policy, and the AUX adapter rule that a source-PHY rejection prevents the
sink lane-setting write. The actual HPO register map and ATOMBIOS command
executor remain production integration dependencies.


### HPD polling fallback

A portable `Dcn401HpdPollingService` now consumes the HPD controller's
`DC_HPD_SENSE_DELAYED` sample and reports first-sample/change/no-change
transitions. It is suitable for a scheduled polling fallback while the Haiku
PCI interrupt dispatch and hotplug notification path are being built. It does
not enable the HPD interrupt or install a kernel ISR; callers must schedule
polling and deliver any resulting connector state change themselves.

The polling fallback is now owned by `HaikuRdna4Device`: after AUX/MMIO
initialization, the caller may explicitly call `InitializeHpdMonitor()` and
then poll a validated HPD source with `PollHpd()`. The device tears down the
monitor before shutting down the shared AUX/MMIO register interface, and
`HasPendingCleanup()` includes monitor ownership. Poll scheduling and
connector event delivery remain the caller's responsibility; no PCI IRQ or
app_server hotplug event path is installed by this step.


### UHBR source/sink link configuration stage

The driver now has an explicit link-configuration stage before FEC setup and
training. `BuildDp21UhbrLinkConfig()` converts the rate/lane tuple selected
by `SelectDp21Link()` into a validated configuration, checking that the
reported line-coded capacity matches the selected UHBR rate and lane count.
The DPCD encoder uses the DP 2.x `DP_LINK_BW_SET` codes UHBR10=0x01,
UHBR13.5=0x04 and UHBR20=0x02; it also encodes lane count plus optional
Enhanced Framing, optional 0.5% downspread, and 128b/132b channel coding.

`Dp21UhbrAuxTrainingOps::ConfigureLink()` first enables/configures the HPO
source output through the source-PHY adapter, then writes the sink DPCD
registers: downspread control (0x107), lane count (0x101), link bandwidth
(0x100), and main-link channel coding (0x108). If a sink write fails, it
attempts to disable the source output. If source configuration itself fails,
no sink configuration writes are attempted and source disable is attempted.
The bring-up state machine now runs link configuration, FEC prepare, UHBR
training, and FEC enable in that order. It disables the source output on
configuration, FEC-prepare, training, or FEC-enable failure.

The HPO adapter creates typed ATOMBIOS transmitter-control requests for
ENABLE, DISABLE, and SET_VOLTAGE_AND_PREEMPHASIS. The requests include the
ATOMBIOS encoder object, transmitter index, HPD source, HPO engine ID, lane
count, and link-rate-derived pixel clock. The actual ATOMBIOS command-table
executor is still an injected backend and is not implemented in this branch.
The portable tests cover rate selection/config conversion, DPCD register
writes, source/sink rollback, output enable/disable request construction, and
bring-up failure cleanup.


### Sink capability acquisition and link selection integration

The UHBR sink decoder now requires a successfully read
`DP_MAIN_LINK_CHANNEL_CODING` byte at DPCD 0x006 with
`DP_CAP_ANSI_128B132B` set. A new `ReadDp21Capabilities()` AUX reader first
reads that byte; only when 128b/132b is advertised does it read the three-byte
range 0x2215..0x2217 (UHBR supported rates, training AUX interval and cable
attributes). It then intersects sink, cable and already-qualified source
rates. A sink that lacks 128b/132b support or has no usable UHBR intersection
returns Unsupported rather than proceeding to link setup.

`SelectDp21UhbrLinkConfig()` now joins the normalized capability result to
`SelectDp21Link()` and the DPCD/source link-config encoder. It verifies the
selected line-coded capacity and returns a config carrying the chosen UHBR
rate, lane count, Enhanced Framing and downspread settings. The full portable
workflow passed the capability reader, link selection/config bridge, AUX
configuration, UHBR training and HPO source-policy tests in run
`53220556359` (push) for commit `22b5a0af33a970f7d9bd27edba407bc984076915`.
This remains host-side validation; no physical sink or Navi48 has been used.


### LTTPR and active-retimer fail-closed policy

The AUX capability reader now probes DPCD `DP_PHY_REPEATER_CNT` at 0xF0002.
A native NACK is treated as no LTTPR; transport failures remain AUX errors.
A nonzero repeater count returns `UnsupportedTopology` and clears usable
rates. A cable reported as `CableTypeRetimerActive` is also rejected until
there is an LTTPR/retimer-aware training implementation. This is deliberate:
the current training engine programs and polls the DPRX DPCD region only and
must not train through an unqualified repeater as if it were a direct sink.

This branch therefore supports only the direct-DPRX UHBR training topology
at this stage. LTTPR 1–8 training, per-repeater training patterns/status and
intervals, transparent/non-transparent repeater mode selection, and active
retimer cable qualification remain required for full DP 2.1b interoperability.


### DCN401 HPO link-encoder register maps and enable sequencing

The HPO register map is no longer left entirely to a caller-supplied board
map. The pinned Linux DCN401 resource implementation establishes that the
HPO DP link encoder uses the DCN31 HPO encoder implementation, the
DCN3.2 HPO field masks, and the DCN4.1.0 generated register offsets. This
combination matters: using DCN3.1/3.2 offsets for a DCN401 instance would
address the wrong register blocks.

The branch now provides
`Dcn401Navi48HpoDpPatternRegisterMaps()` and
`Dcn401Navi48HpoDpControlRegisterMaps()`, based on
`dcn_4_1_0_offset.h` and `dcn_4_1_0_sh_mask.h` at pinned Linux commit
`b82f0759346617b2cb84d8cc2d4a179795d4efd0`. For HPO instances 0..3,
the control/status/clock register indices are:

| HPO instance | DPHY control | DPHY status | Link clock control |
| ---: | ---: | ---: | ---: |
| 0 | 0x36b4 | 0x36b5 | 0x369f |
| 1 | 0x3788 | 0x3789 | 0x3773 |
| 2 | 0x385c | 0x385d | 0x3847 |
| 3 | 0x3930 | 0x3931 | 0x391b |

All use DCN register base selector 2. The relevant masks are clock enable
0x1, DPHY status 0x1, DPHY reset 0x2, DPHY enable 0x1, precoder enable 0x4,
and lane count 0x300 at shift 8. Lane encodings follow the upstream HPO
implementation: one lane=0, two lanes=1, four lanes=3.

The audit also found and fixed a mode-encoding hazard in the prior
injected-pattern tests. Linux `enum dp2_link_mode` defines TPS1=0, TPS2=1,
link-active=2 and test-pattern=3. The MODE field is mask 0x30, shift 4.
The previous test fixture used arbitrary 0/1/2 values with a different mask;
the Navi48 factory now supplies the generated values rather than requiring
callers to reconstruct them.

`Dcn401HpoDpLinkControlWriter` now implements the upstream link-enable
sequence: read enabled status, enable the link clock, pulse DPHY reset only
when transitioning from disabled, then enable DPHY and precoder and program
lane count. Disable clears DPHY enable before disabling the link clock.
Updates are serialized through the shared DCN register-I/O lock and preserve
unrelated fields. A failed enable attempts best-effort DPHY/clock rollback.
The HPO backend now composes this writer with the ATOMBIOS PHY enable/disable
requests, rolling back the BIOS PHY enable if the local HPO link encoder
cannot be enabled.

Portable tests cover all four generated register maps, exact mode values,
field preservation, reset pulse ordering, no reset when already enabled,
lane encodings, disable order, and BIOS/local backend composition. The map
values are pinned to generated Linux definitions; they still require a full
Haiku build and physical Navi48 qualification before hardware use.


### DCN401 HPO link-control integration and engine-ID correction

The generated HPO register maps are now consumed by a concrete
`Dcn401HpoDpLinkControlWriter`. It performs the DCN31/32 HPO link-enable
sequence against the DCN401 generated offsets: read the enabled status,
enable the link clock, pulse DPHY reset only when the link was disabled,
then set DPHY enable, precoder enable and lane-count encoding. Disable
clears DPHY enable before clearing link-clock enable. All register updates
use the shared DCN MMIO lock and masked read-modify-write. The HPO backend
now requires this writer, composes it with ATOMBIOS transmitter enable/
disable, and attempts to disable the ATOMBIOS PHY if local link enable fails.

A further upstream cross-check corrected the HPO engine identifier
semantics. In the pinned AMD Display Core `enum engine_id`, DIGA..DIGG
and other engines precede `ENGINE_ID_HPO_DP_0`; the four DP HPO engine IDs
are 12, 13, 14 and 15. The ATOMBIOS `TRANSMITTER_CONTROL` v1.7 path
converts the engine ID to the zero-based firmware HPO instance by
subtracting `ENGINE_ID_HPO_DP_0`. Haiku now preserves the distinction:
`hpoEncoderInstance` is 0..3, while `hpoEngineId` must be 12..15 and must
equal 12 + instance. Mismatched or out-of-range identifiers fail closed.
The previous tests used small arbitrary IDs (5/6); those fixtures have
been corrected to the actual enum values.

The portable HPO tests now verify the exact four-instance DCN401 register
maps, DP2 link-mode encoding, reset pulse ordering, no reset when already
enabled, lane encodings, disable behavior, backend composition, and
HPO engine-ID mismatch rejection. A separate pre-existing UHBR bring-up test
also had a stale one-argument fake `WaitForIntraHopClear` overload that
hid the two-argument pure virtual method; that obsolete overload was removed.

The real ATOMBIOS command-table v1.7 executor is still not present. The
backend interface remains an injected executor; no command-table execution,
full Haiku kernel build, or physical Navi48 DP output is claimed by these
portable tests.


### ATOMBIOS transmitter request object-ID correction

The HPO-to-ATOMBIOS request path now preserves both object identities:
the internal encoder object ID is retained for source transmitter routing,
while the connector object ID is carried separately for the ATOMBIOS
`connobj_id` field. The Linux Display Core v1.7 transmitter-control
implementation passes `cntl.connector_obj_id.id` into `connobj_id`; it does
not pass the encoder object ID. The earlier Haiku request model only carried
the encoder object ID, which would have been incorrect for a real
`TRANSMITTER_CONTROL` command.

`Dcn401HpoDpPhyContext` and
`Dcn401AtomBiosTransmitterControlRequest` now carry both IDs, the topology
builder copies the connector object ID from the resolved route, and the
output/FFE request builders preserve it. The executor boundary rejects
requests with a missing connector ID. Tests assert that connector ID
0x100 remains distinct from internal encoder object ID 0x211e through both
PHY context and transmitter-control request construction.

The portable test run also caught two CI fixture/build-list issues:
the cable capability fixture advertised cable type but omitted the
UHBR10-capable bit (changed from 0x08 to 0x09), and the integrated bring-up
compile command had duplicate source-file entries after dependency
correction. Both have been corrected. The HPO backend portable test has
passed with the generated DCN401 maps and engine-ID validation; the
integrated workflow is being rerun after the build-list correction.


### ATOMBIOS transmitter-control v1.7 payload encoder

A portable v1.7 payload builder now translates the typed HPO transmitter
request into the 60-byte `dig_transmitter_control_parameters_v1_7`/
DMUB v1.7 wire layout. It validates the HPO engine/instance, connector
object-ID low byte, PHY A-D index, HPD source, lane count, symbol clock and
FFE preset before producing any payload.

The mapping follows the pinned Linux `command_table2.c`,
`command_table_helper.c`, `dce112/command_table_helper_dce112.c`, and
`atomfirmware.h`:
- PHY IDs A-D are 0..3.
- HPO instance is `hpoEngineId - ENGINE_ID_HPO_DP_0` (12..15 -> 0..3).
- HPD selectors are one-based (`hpdSource + 1`).
- DIG front-end select is zero because DCN31/401 manually connects DIG FE.
- Connector object ID is the low eight-bit `graphics_object_id.id`, not
  the raw 16-bit object ID and not the internal encoder object ID.
- DP MST dig mode is 5; the symbol clock is `pixelClockKHz / 10`.
- The direct ATOM transmitter-control action values are DISABLE=0,
  ENABLE=1 and SETUP_VSEMPH=11. The HPO output method uses ENABLE/DISABLE,
  not the distinct ENABLE_OUTPUT/DISABLE_OUTPUT action codes.

The payload builder zeros all reserved fields and asserts a 60-byte layout.
Tests check the FFE, enable and disable encodings, PHY/HPD/HPO selectors,
connector-ID extraction, symbol-clock conversion, reserved zeroing and
invalid-ID rejection. This is only payload construction; the firmware
command-table revision discovery and safe ATOM interpreter/DMUB transport
are still required before this can execute on hardware.


### Bounds-checked ATOMBIOS DIG1 transmitter-control table discovery

Added `kernel/atom_bios_command_table.h/.cpp` and portable tests. The
locator validates the PCI option-ROM signature, ATi/ATOM signatures, ROM
header bounds, master command table bounds, the `DIG1TransmitterControl`
master-table entry (index 76 in the 81-entry master command table), command
table bounds, format/content revision 1.7, and at least 60 bytes of
parameter space. It returns a read-only table view and never executes BIOS
bytecode.

The v1.7 payload encoder and table locator are now distinct layers:
- the encoder validates and serializes the 60-byte v1.7 request;
- the locator proves that the supplied VBIOS contains a bounded
  `DIG1TransmitterControl` table with the expected revision and parameter
  space;
- a future executor must still safely invoke that table through an ATOM
  interpreter or the supported firmware/DMUB path.

The existing RadeonHD ATOM interpreter was reviewed as a possible reuse
candidate. Its `atom_parse()` API does not receive a BIOS image length, and
its `CU8/CU16/CU32` helpers and command-table execution path read directly
from BIOS offsets without the bounds model required by this kernel driver.
It is therefore not reused for Navi48. The new locator is explicitly
bounds-checked and does not grant permission to execute untrusted table
bytecode.

The test fixture builds a synthetic ROM/master-table layout and checks
successful v1.7 lookup, missing entries, invalid signatures, truncated
master/command tables, wrong revisions and insufficient parameter space.
CI now builds and runs this test independently. The previous full portable
workflow on commit `c942a86428c9502338eb6c7c0af8c705a2d8e993` completed
successfully, including the Haiku RDNA4 probe syntax check; the new table
locator test is being added in the current run.


### ATOMBIOS v1.7 request-to-transport adapter

Added `Dcn401AtomBiosV17Executor`, which implements the existing typed
transmitter-control executor interface. At construction it validates and
caches the bounded v1.7 table view. For each request it validates FFE
support where applicable, builds the 60-byte payload, and hands the
read-only table view and payload to an injected
`Dcn401AtomBiosV17CommandTransport`. Invalid ROMs, missing tables,
unsupported revisions, invalid requests and unsupported presets are
rejected before transport invocation. Transport errors are propagated.

This deliberately stops at a narrow execution boundary. The transport must
still be implemented using a safe, bounded ATOM interpreter or a documented
firmware command path. The old RadeonHD interpreter is not used because its
BIOS offset reads are not bounded by a supplied image size. The adapter is
therefore a complete request/table-validation layer, not yet a real
hardware command-table executor.

The HPO backend test now includes synthetic-ROM tests for the adapter:
valid v1.7 table, exact table view, payload propagation, unsupported FFE
preset, transport failure, and invalid ROM rejection. Full portable workflow
run `53222302514` passed for commit
`5596540f5905a9232691c84dd3721cb169b29eb7`, including the new table
locator and adapter tests, HPO link control tests, integrated UHBR bring-up
tests and the Haiku probe syntax check.


### Capability-driven direct-DPRX bring-up API

A new `BringUpDp21UhbrLinkFromAux()` orchestration entry point now joins
the previously separate stages: it reads sink coding/rate/cable/LTTPR
capabilities over AUX, selects a supported UHBR rate and lane count for the
requested payload, configures the source HPO output and sink DPCD, prepares
FEC, runs TPS1/TPS2/CDS training, and enables FEC after training. Its report
separately records capability-read status, link-selection status, source/sink
link-config status, training result, FEC status and cleanup status. Capability
or topology rejection occurs before source output configuration.

The Haiku device composition root now exposes
`HaikuRdna4Device::ReadDp21Capabilities()`, using its owned AUX channel, so
callers do not need to reach into the AUX device to perform the initial sink
capability read. The borrowed AUX channel remains available for constructing
the FEC and UHBR training adapters while the device is initialized.

The end-to-end portable test covers a successful direct UHBR10 path, a sink
without 128b/132b capability, an LTTPR topology, and insufficient link
bandwidth. Full portable workflow run `53221965469` completed successfully
for commit `c942a86428c9502338eb6c7c0af8c705a2d8e993`, including both
capability-driven bring-up tests and the Haiku probe add-on syntax check.
This remains host-side validation only.


### Read-only VBIOS ROM acquisition through the Haiku PCI lease

The Haiku PCI lease now exposes an optional read-only VBIOS mapping path.
It reads the PCI expansion-ROM BAR and maps it only when the ROM decode
enable bit is already set. It does not enable ROM decode, write the ROM BAR,
or change PCI command state. It also requires a type-0 PCI endpoint, checks
the ROM BAR address against the PCI manager's cached address, enforces a
512-byte minimum and 2 MiB maximum, and validates the option-ROM 0x55AA
signature before publishing the image pointer.

The mapping is read-only and uncached, page-aligned internally, and its
area lifetime is tied to `HaikuDcn401DeviceLease`. Teardown unmaps the VBIOS
area before BAR5 and PCI reservation cleanup. Failed unmaps retain the area
handle for retry; invalid-signature mappings are also retained if cleanup
fails. `HaikuRdna4Device` exposes `MapVbiosRom()`, `VbiosData()`, and
`VbiosSize()` to the ATOMBIOS discovery layer.

This path deliberately returns `B_NOT_ALLOWED` when firmware/boot policy
has left the ROM BAR disabled. It will not turn the ROM BAR on merely to
read it. Thus it does not guarantee that every board exposes a readable
option ROM; boards with disabled ROM decode still require a trusted VBIOS
source or a separately reviewed ROM-enable policy.

The PCI lease tests now cover disabled ROM decode, successful read-only
mapping, mismatched ROM BAR base, bridge-header rejection, mapping failure,
invalid signature, retryable unmap failure, and proof that mapping does not
write PCI configuration. The test run for commit
`2da0b8fb5256ddaad2e014f63cdbf9533adedc8e` passed this lease test; full
workflow completion is pending.


### DCN401 GPIO pin/register translation and MMIO segment base

The GPIO route layer has now been checked against the pinned Linux
`hw_translate_dcn401.c`, `dcn_4_1_0_offset.h`, and
`dcn_4_1_0_sh_mask.h` definitions. The fixed DDC/HPD register indices in
`dcn401_gpio_route.cpp` match the generated register names:
- DDC1..DDC4 `DC_GPIO_DDCx_A`: 0x28d1, 0x28d5, 0x28d9, 0x28dd.
- DDC Y/EN/MASK registers are respectively A+2, A+1 and A-1.
- HPD `DC_GPIO_HPD_A`: 0x28f5, with the same Y/EN/MASK relative indices.
- DDC data and clock masks are 0x100 and 0x1.
- HPD1..HPD4 masks are 0x1, 0x100, 0x10000 and 0x01000000.

The source translator's `offset_to_id()` and `id_to_offset()` explicitly
map DDC1..DDC4 to `GPIO_DDC_LINE_DDC1..4` and HPD GPIO masks to HPD1..5.
Haiku routes only HPD1..4 because DCN401 link-encoder construction has only
four initialized HPD register slots. HPD5 is not exposed as a usable link
source. DDC selection remains tied to the validated ATOMBIOS I2C line mux;
the GPIO LUT's raw pin assignment is checked for identity but is not
mistaken for a DCN register index.

A second mapping boundary is now explicit: Linux's
`DCN_BASE__INST0_SEG2` is 0x34c0. The new
`Dcn401Navi48RegisterOffsets()` supplies a static three-entry segment
table with segment 2 set to 0x34c0. The MMIO adapter computes the byte
address as `(segmentBase + registerIndex) * 4`, matching the upstream
`REG()` macro. New `HaikuRdna4Device::InitializeAux(auxInstance)` and
`Initialize(..., auxInstance)` overloads use this verified offset table
instead of requiring a caller to supply arbitrary segment bases.

The GPIO pin and route sources, ATOMBIOS command-table sources, and PSP
memory/transport sources have also been added to the actual kernel add-on
Jamfile; portable tests alone do not prove that a source file is linked into
the driver. The current branch's latest completed full portable workflow
before this register-offset change passed. The new register-offset test is
being rerun now.


The updated full portable workflow completed successfully on commit
`679de0bcb2dae4db5ff24cbb16dc0091f1740270` (run `53223367808`). It
includes the read-only VBIOS lease tests, generated DCN401 register-offset
test, ATOMBIOS v1.7 table locator and payload adapter, GPIO route tests,
HPO link-control tests, integrated UHBR bring-up tests, firmware verifier
tests and the Haiku RDNA4 probe syntax check. This is still not a full Haiku
kernel/accelerant build or a physical Navi48 DP link test.
