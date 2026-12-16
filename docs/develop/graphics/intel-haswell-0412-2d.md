# Intel Haswell 8086:0412 2D/display driver work plan

> **CPU-only 2D pivot (2026-12-04):** This plan predates the current implementation.
> The HD 4600 2D engine now uses synchronous CPU framebuffer operations (copy,
> fill, invert, and spans); the BCS ring, completion page, and userspace BCS
> sequence interface have been removed. If initialization detects a stale
> enabled BCS ring, it stops further fetches where possible, pins the GGTT, and
> refuses to initialize because old in-flight accesses cannot be authenticated.
> CPU raster regression tests have been added. This change has not yet been
> build-validated or hardware-validated; earlier BCS sections below are historical.


Status: initial hardening branch; not a claim of completed Haswell overlay support or a tested full driver.

## Hardware identity

- PCI vendor/device: `8086:0412`
- Intel device-table name in this tree: `Haswell GT2 Desktop`
- Graphics family: Haswell, Gen7.5 / GT2
- The device is already present in `src/add-ons/kernel/drivers/graphics/intel_extreme/driver.cpp` and maps to `INTEL_MODEL_HAS`.
- Do not add a duplicate PCI driver or replace the existing Intel driver. Extend `intel_extreme` and its accelerant.

## Existing implementation found in this repository

- Kernel driver: `src/add-ons/kernel/drivers/graphics/intel_extreme/`
- Accelerant: `src/add-ons/accelerants/intel_extreme/`
- Shared hardware definitions: `headers/private/graphics/intel_extreme/intel_extreme.h`
- Haswell is generation 7 in `DeviceType::Generation()`; `DeviceType::HasDDI()` returns true for the Haswell group.
- The accelerant already has a command-ring engine in `engine.cpp`, including screen-to-screen blit, solid rectangle fill, and invert rectangle commands.
- The accelerant already has overlay allocation, capability, constraints, and show/hide code in `overlay.cpp`. That implementation uses the legacy overlay-flip command path for non-i965 devices. It must not be assumed to be the Haswell sprite-plane implementation without checking the Haswell display-plane register model.
- Therefore this work is a Haswell-specific hardening/feature-completion effort, not a new blank driver.

## Scope and compatibility rules

1. Preserve all existing Intel device IDs and generation paths.
2. Keep Haswell selection behind `INTEL_MODEL_HAS` / `INTEL_GROUP_HAS`; do not widen a Gen7.5 register path to unrelated generations.
3. Do not advertise an overlay format or scaling ratio until the actual Haswell plane format/stride/offset restrictions have been verified.
4. Retain software fallback for every unsupported 2D operation.
5. Do not enable speculative MMIO writes, guessed register offsets, or unverified power/clock sequencing.
6. Synchronize GPU writes, CPU mappings, display scanout, and overlay buffer lifetime. Do not free a buffer while a plane or ring command can still reference it.

## Display output and resolution targets

Intel's published HD Graphics 4600 specification lists up to three displays, with SKU/platform/board dependent outputs. Published maxima for the HD Graphics 4600 include:

| Output | Published maximum |
|---|---:|
| DisplayPort | 3840 x 2160 @ 60 Hz |
| eDP | 3840 x 2160 @ 60 Hz |
| HDMI | 4096 x 2304 @ 24 Hz |
| VGA | 1920 x 1200 @ 60 Hz |

These are the Intel-published limits for the Core i7-4770 / HD Graphics 4600 reference configuration (PCI device ID 0x412). Treat these figures as the specification authority for this project. They are not a promise that a particular motherboard exposes every connector; board wiring, firmware/VBT, attached sink, EDID, and link configuration still determine which of the published outputs are physically usable. The published maximum is three displays. The 2 GB "Graphics Video Max Memory" figure is a maximum shared-memory allocation specification, not dedicated VRAM and not a fixed amount that the driver may reserve. Actual mode setting must validate the requested mode against the Intel output ceiling as well as EDID, connector routing, pixel clock, link rate, and pipe/transcoder limits. Do not advertise a mode above the applicable Intel output maximum.

Recommended mode-validation coverage: 640x480, 800x600, 1024x768, 1280x720, 1366x768, 1600x900, 1920x1080, 1920x1200, 2560x1440, 2560x1600, and 3840x2160, with refresh rates restricted by the applicable Intel output maximum and the sink's EDID. For the i7-4770 reference: HDMI must not exceed 4096x2304@24Hz; DisplayPort/eDP must not exceed 3840x2160@60Hz; VGA must not exceed 1920x1200@60Hz. Intel's output table does not publish a DVI maximum for this SKU, so do not infer one from the HDMI or DP limits.

Framebuffer storage targets:
- Primary format: Haiku `B_RGB32` (validate byte order against the existing accelerant and display plane).
- Also retain existing supported depths where the hardware path supports them.
- Compute pitch and allocation with checked arithmetic and required hardware alignment; do not infer pitch from visible width.
- Test 1-, 2-, and 3-buffer memory footprints, including alignment and reserved graphics memory.

## 2D acceleration work

The Haswell path now allocates a dedicated 64 KiB Blitter Command Streamer
(BCS) ring in GGTT memory. Its register base is `0x22030`; the existing render
command streamer remains at `0x02030`. Haswell 2D packet submission and idle
polling select BCS, while older Intel generations retain the render-ring
path. If BCS allocation or initialization fails, the accelerant advertises
zero 2D engines and refuses engine acquisition rather than sending BLT packets
to the wrong command streamer.

Haswell BLT surface validation restricts the engine to 8/16/32 bpp, checks
linear pitch and the complete framebuffer aperture extent, and rejects
rectangles outside the virtual framebuffer. Overlapping same-surface copies
are rejected unless pitch is 64-byte aligned, matching the Haswell PRM's
coherency restriction for overlapping linear BLTs. Requests are rejected
rather than clipped at this stage. The Haswell path now has a source-level
MI_FLUSH_DW completion fence and sequence-bearing sync tokens, plus span fill
through one-row XY_COLOR_BLT packets. CPU/GPU visibility and actual command
execution still require build and physical-device validation.


The Haswell path now allocates a dedicated 64 KiB Blitter Command Streamer
(BCS) ring in GGTT memory. Its ring registers are based at `0x22030`, while
the existing render command streamer ring remains based at `0x02030`.
Haswell 2D command submission, ring-space accounting, and idle polling select
the BCS ring; older Intel generations continue to use the primary render ring.
If the Haswell BCS allocation is unavailable, the accelerant does not advertise
a 2D engine and refuses engine acquisition rather than silently submitting
BLT packets to the render ring.

This is the BCS submission foundation, not a declaration that all 2D
acceleration is complete. The XY source-copy, color-fill, and invert packet
builders are routed to BCS on Haswell, with surface and rectangle validation.
Unsafe overlapping copies are rejected when the Haswell PRM's coherent-copy
pitch condition is not met. A documented MI_FLUSH_DW post-sync write now
provides the completion record; ring HEAD/TAIL equality is not used as its
completion proof. Span fills use validated one-row XY_COLOR_BLT packets.


The existing BLT ring path should be audited before new commands are introduced.

Required work:
- Validate source/destination rectangles and clip to the active virtual framebuffer.
- Check arithmetic overflow in right/bottom calculations before forming BLT packet coordinates.
- Confirm pixel format, pitch, tiling mode, and surface base for Haswell.
- Handle overlapping screen-to-screen copies with the correct direction or a safe fallback.
- Ensure ring space waits have a bounded timeout and report a failure rather than submitting a partially formed packet.
- Reject null parameter arrays and BLT rectangles whose 16-bit exclusive right/bottom coordinates would overflow. The current accelerant skips those malformed/unrepresentable operations rather than emitting wrapped packet coordinates.
- Keep the Haswell MI_FLUSH_DW completion fence and token path covered by packet tests and physical hardware validation; do not replace it with ring HEAD/TAIL polling.
- Keep unsupported alpha compositing, pattern operations, and color expansion on the software path until explicitly implemented and tested.

## Legacy overlay compliance finding

The existing `overlay.cpp` path is not a compliant Haswell/HD Graphics 4600 sprite-plane implementation. It programs the legacy overlay register structure and submits legacy overlay-flip commands through the render ring. Haswell instead uses Gen7.5 display sprite planes, with Haswell-specific register semantics (including `SPROFFSET` in place of the Ivy Bridge `SPRLINOFF` / `SPRTILEOFF` pair) and surface-register arming. The Intel HD Graphics 4600 product page specifies display outputs and maximum display modes; it does not certify this legacy overlay path or define its sprite-plane programming.

Safety change: on `INTEL_GROUP_HAS`, the accelerant now reports zero overlay channels, an empty supported-colorspace list, and zero overlay features. The legacy buffer-release, constraints, allocate, release, and configure hooks are withheld. The old path remains available to generations for which it was designed; no Haswell sprite-plane support is claimed yet.

## Overlay work

Intel's Haswell programmer reference describes display sprite planes as the video-overlay mechanism. The Intel 4th-generation developer guide and the Haswell PRM are the register-level authority for sprite plane programming; the HD Graphics 4600 product specification remains the authority for product-level output limits. Do not infer overlay format support, scaling ranges, or sprite-plane count from the product specification alone.

Separate the old overlay engine path from Haswell display sprite-plane support.

MMIO mapping inspection: the kernel maps the device's graphics MMIO BAR, initializes the six encoded register-block bases according to whether the detected platform has a PCH split, and publishes those bases through `intel_shared_info::register_blocks`. The accelerant's `read32()` / `write32()` helpers add the selected block base to the encoded register offset.

The upstream Haswell i915 register definitions use `_SPRA_*` at absolute MMIO `0x70280` and `_SPRB_*` at `0x71280`; the pipe selector is explicitly a two-entry A/B selector. Haiku's `REGS_NORTH_PLANE_CONTROL` base is `0x70000`, so the corresponding encoded offsets are `0x0280` and `0x1280`. No Haswell Pipe C sprite register set is defined by this mapping. The Haswell `SPROFFSET` register is at `0x702a4` / `0x712a4`, replacing the older separate linear/tiled offset registers. The branch now defines the A/B control, stride, position, size, surface, and offset registers plus the documented format fields in `intel_extreme.h`. Pipe C is explicitly ineligible; never derive a C sprite address by adding another 0x1000.

Format/stride findings:
- The i915 Haswell path accepts packed YUV 4:2:2 in YUYV, YVYU, UYVY, and VYUY byte orders, plus XRGB8888 and XBGR8888 32-bit RGB byte orders. The format selector is SPR_CTL[27:25], YUV order is [17:16], and the RGB order selector is bit 20. Haswell requires the pipe CSC enable bit for the sprite path in the upstream driver. The branch defines only the YUV422 and RGBX8888 format encodings and the byte-order fields; Haiku colorspace-to-memory-byte-order mapping still needs a runtime/test confirmation before advertising either format.
- Linear stride must be 64-byte aligned, encoded in SPR_STRIDE[14:6], and must not exceed 16 KiB without scaling (4 KiB with scaling). Surface base addresses are graphics-aperture offsets and must be 4 KiB aligned. Initial Haiku support should use linear surfaces only, no scaling, no rotation, and stride <= 16 KiB. Do not expose a scaling mode until the Haswell register programming and watermarks are independently validated.
- The surface write arms the double-buffered plane update. The plane control and associated registers latch at start of vblank (or when the pipe/plane is disabled), so a successful MMIO write alone does not mean the old surface can immediately be freed. Use a posting read and a bounded vblank/disable completion wait before releasing a surface.

Pipe routing and lifecycle requirements for the eventual implementation:
1. Resolve the display pipe from the connected `Port::GetPipe()` assignment, then verify `Pipe::Index()` and `Pipe::IsEnabled()`. Only A/B have Haswell sprite register sets. Reject Pipe C/D and reject ambiguous routing (more than one active candidate) rather than guessing.
2. Before claiming the sprite plane, inspect its control register. If firmware or another client has already enabled it and there is no matching shared ownership record, return busy; do not silently steal it.
3. Serialize all overlay operations across primary/cloned accelerants with the shared `accelerant_lock`. Store active pipe, buffer aperture offset/base, stride, and pending-retirement state in shared state—not only in the per-clone `gInfo`.
4. Model buffers as allocated -> programmed/pending -> active -> disabling/retired -> freed. The surface write arms the update. After posting-read, wait for a bounded vblank before treating a new surface as active or releasing the previous one. On timeout, keep both potentially referenced allocations pinned and return an error; never free on an uncertain latch.
5. On hide/release, write sprite control with enable cleared, write surface zero to arm the disable, posting-read surface, and wait for vblank before freeing the buffer. The upstream i915 disable path uses control=0 followed by surface=0 and a posting read.
6. Call the same disable-and-retire path at the start of `intel_set_display_mode()`, before DPMS changes or framebuffer replacement. Primary accelerant teardown must disable and retire any shared active plane before destroying shared locks. If vblank completion cannot be confirmed, leave memory pinned until reset rather than risking scanout use-after-free.
7. The current Haswell accelerant exposes one global overlay channel. Keep this single-channel policy until resource arbitration and multi-display behavior are implemented.

This is register-level progress, not yet a complete overlay path. The branch now has explicit A/B register definitions and format/stride constants, but it does not yet implement the shared ownership state machine, callback operations, mode-change/teardown integration, or a verified vblank-latch completion path. Keep Haswell overlay callbacks disabled until those items are implemented and tested on hardware.

Before advertising overlay support on Haswell:
- Identify the Haswell sprite plane registers and pipe association from the Haswell-specific PRM. Do not copy Ivy Bridge's three-plane A/B/C register table into Haswell code: Haswell's sprite register model must be selected by the Haswell platform path, and the upstream i915 implementation uses the Haswell sprite register mapping plus the Haswell-specific SPROFFSET register. Verify the exact plane/pipe mapping against the Haswell PRM before exposing a Haiku overlay count.
- The Haswell path consolidates the legacy linear and tiled offsets into SPROFFSET; do not program Ivy Bridge SPRLINOFF/SPRTILEOFF as though they were interchangeable on Haswell. The surface register write arms the double-buffered update. Follow the documented control-then-surface programming sequence and perform the required posting read / completion handling.
- The sprite stride field is in 64-byte units for linear surfaces; enforce 64-byte stride alignment. The documented maximum stride is 16 KiB without scaling and 4 KiB with scaling. These are register constraints, not optional allocation preferences.
- Read and document the plane control, stride, surface, Haswell offset, source-size, destination-position, and scaler register definitions from the Haswell programming reference. Use the existing encoded-register / register-block accessor (`read32` / `write32`) only after confirming the register block index and BAR mapping for each register.
- Validate supported pixel formats and chroma ordering from the plane format field.
- Validate even-width/chroma alignment for packed 4:2:2 and plane alignment for planar/semi-planar formats.
- Implement clipping, scaling bounds, color conversion, and buffer lifetime rules.
- Use vblank/flip completion and explicit GPU/CPU cache synchronization.
- Expose only one overlay if the hardware/resource arbitration allows one; do not promise multiple independent overlays.

The Haswell Gen7.5 sprite-plane control format field documents packed YUV 4:2:2, RGB 32-bit 2:10:10:10, RGB 32-bit 8:8:8:8, RGB 64-bit 16:16:16:16 floating point, packed YUV 4:4:4, and extended-range RGB 10:10:10:10 formats. YUV 4:2:2 byte order is separately selected (YUYV, UYVY, YVYU, or VYUY); RGB channel order is also separately selected where applicable. For the initial Haiku implementation, restrict the exposed set to YUYV, UYVY, and XRGB8888 only after the Haiku colorspace mapping and the exact Haswell plane register encoding are verified. Do not advertise NV12: it is not among the sprite-plane packed formats documented here, and the plane's UV addressing model must not be guessed. The sprite plane's surface write arms a double-buffered update at vertical blank; use the documented flip/arming sequence rather than the old overlay-flip command. The existing legacy overlay code's `B_YCbCr422` support is not by itself proof of Haswell sprite-plane support.

## Haswell BCS ring implementation

- Added `intel_shared_info::blitter_ring_buffer` to the shared kernel/accelerant
  ABI and `INTEL_BLITTER_RING_BUFFER = 0x22030`.
- The kernel allocates a 64 KiB GGTT ring only for `INTEL_GROUP_HAS`.
- The primary accelerant initializes and disables the BCS ring alongside the
  existing render ring. Ring setup now rejects missing, non-power-of-two, and
  undersized allocations before programming MMIO; teardown disables hardware
  before destroying the ring lock.
- Haswell 2D fill/copy/invert packet submission and idle polling use BCS.
  Older devices retain the existing render-ring selection.
- Haswell reports no 2D engine and rejects acquisition if the BCS ring is
  unavailable.

The code has not been built with Haiku Jam or run on an HD Graphics 4600.
The Haswell MI_FLUSH_DW packet and GGTT post-sync destination now follow the
Haswell Volume 2b command-reference definition (BlitterCS, ordered immediate
DWord writes). The scratch-page token protocol and fail-stop timeout path are
implemented in source, but command acceptance, CPU visibility, overlap
behavior, and actual BLT completion remain unverified on hardware. A timed-out
BCS ring is disabled until driver reinitialization; a full hardware reset and
recovery sequence is not implemented. The new
`HaswellBlitterFenceTest` target checks the MI_FLUSH_DW header, GGTT address
encoding, immediate DWord payloads, packet size, and ring alignment. The new
`HaswellBlitterValidationTest` target checks supported surface formats,
pitch/aperture bounds, rectangle edges, copy bounds, and overlap pitch rules.
Neither test target has yet been run in a Haiku build environment.

## Work landed in this branch

- Added an explicit failed state to the command queue.
- Reject malformed/disabled ring configurations and reserve even-sized (8-byte aligned) packet slots.
- Pad odd-dword packets with a NOOP so the next command remains aligned.
- On a ring-space timeout, abandon the queued batch and do not publish a new tail pointer; this avoids continuing to write into a potentially full ring.
- On a failed queue batch, restore the software-side ring position/space accounting because the batch tail was never published.
- This change is not yet hardware-tested. The full Haiku build and 8086:0412 runtime tests remain required.

## Implementation sequence

1. Baseline: build the current `intel_extreme` kernel driver and accelerant unchanged; record current behavior on 8086:0412.
2. Instrumentation: capture PCI config, BAR sizes, VBT, PCH ID, register blocks, pipe/plane state, EDID, and current mode list.
3. BLT hardening: add clipping/overflow validation, correct overlap handling, and reliable completion/error reporting.
4. Haswell display validation: verify connector routing, pipe/transcoder/plane state, and mode filtering against EDID and link limits.
5. Sprite-plane overlay: implement only after register/format restrictions are verified; keep legacy overlay code intact for older supported generations.
6. Add tests and hardware logs; only then enable the feature flags for Haswell.

## Acceptance tests

- Driver binds to 8086:0412 and reports Haswell GT2 Desktop.
- No regressions on existing Intel IDs/generations.
- Modes rejected when EDID, connector, clock, or link bandwidth cannot support them.
- Fill, invert, and screen blit pass boundary, clipping, overlap, and high-resolution tests.
- Engine synchronization completes or returns a bounded error; no indefinite spin.
- Overlay is not advertised until the correct Haswell plane implementation is active.
- Overlay tests cover YUY2/UYVY ordering, alignment, clipping, scaling, vblank flips, teardown, and concurrent display mode changes.
- Suspend/resume and mode changes leave no stale DMA, ring, or plane references.

## References

- Intel Core i7-4770 / HD Graphics 4600 official specifications (device ID 0x412): https://www.intel.com/content/www/us/en/products/sku/75122/intel-core-i74770-processor-8m-cache-up-to-3-90-ghz/specifications.html
- Intel 2013 Haswell Programmer's Reference Manual: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2013.html
- Intel Haswell PRM, Volume 10: Blitter (2013-12-18): https://cdrdv2-public.intel.com/690983/intel-gfx-prm-osrc-hsw-blitter.pdf
- Haswell/Gen7.5 sprite plane register reference (SPR_CTL): https://www.x.org/docs/intel/HD/IHD_OS_Vol_3_Part3_BJS.pdf
- Intel 4th Generation Core Processor Graphics Developer Guide: https://www.intel.com/content/dam/develop/external/us/en/documents/4th-gen-core-graphics-dev-guide-166010.pdf
- Intel 4th Gen Core graphics developer guide: https://www.intel.com/content/dam/develop/external/us/en/documents/4th-gen-core-graphics-dev-guide-166010.pdf
- Haiku kernel driver source: `src/add-ons/kernel/drivers/graphics/intel_extreme/`
- Haiku accelerant source: `src/add-ons/accelerants/intel_extreme/`


## Follow-up hardening: allocator alignment and vblank result

The accelerant's graphics-memory ioctl already carries a 32-bit `alignment` field. The kernel ioctl handler forwards that field to the GART allocator, but the accelerant helper previously forced it to zero. The helper now accepts an optional explicit alignment and forwards it unchanged. It rejects zero-sized and greater-than-32-bit allocations rather than silently truncating the size field. Existing call sites retain the zero-alignment default; a future Haswell sprite allocation must explicitly request 4096-byte alignment and validate the returned aperture offset.

The existing `wait_for_vblank()` helper previously discarded the result of `acquire_sem_etc()`. It now returns `status_t`, preserving the bounded 21 ms wait result so a Haswell plane path can distinguish a completed retrace from timeout/interruption. Existing callers may ignore the result, but sprite enable/disable and buffer retirement must check for `B_OK` and must not free a surface when the wait fails.

### Verified integration constraints from the current source

- `Port::GetPipe()` and `Pipe::Index()` are available. The accelerant assigns connected ports to pipes in its port-probing flow, including possible Pipe C assignment on generation 7.5. A Haswell sprite selector must enumerate connected ports, reject null/disabled pipes, accept only A or B, and reject duplicate/ambiguous ownership rather than assuming the first connected port is authoritative.
- `Pipe::IsEnabled()` reads the pipe enable bit; it does not prove that a particular port/pipe route is unique. Route validation must use the port assignments as well.
- The shared-info area is zeroed by the kernel before publication. The primary accelerant initializes and destroys `accelerant_lock`; clones share the same shared-info area but do not own lock teardown. Sprite state therefore belongs in `intel_shared_info`, protected by that existing shared lock, and must be retired by the primary before shared lock destruction.
- The current `intel_set_display_mode()` acquires `accelerant_lock`, powers the display down, and frees the old framebuffer early in the transition. Haswell sprite disable/retirement must be inserted after acquiring this lock and before that framebuffer free. It must fail closed if disable cannot be confirmed.
- The existing retrace semaphore is shared, but `wait_for_vblank()` does not identify which pipe generated the event. It is adequate only for a single, already validated active display route; multi-display sprite arbitration needs per-pipe retrace confirmation or a stricter restriction to a single active display.

### Remaining blockers before advertising Haswell overlay

1. Implement the Haswell sprite enable/configure path and token/buffer API; do not reuse legacy `overlay_registers` or overlay-flip ring commands.
2. Add checked 4 KiB-aligned allocation for sprite surfaces and verify the returned aperture/GGTT offset is in range, aligned, and representable by the hardware surface register.
3. Validate one connected, enabled A/B pipe and reject Pipe C, disabled pipes, multiple candidate pipes, or a sprite plane already owned by firmware/another client.
4. Restrict initial operation to verified linear formats, no scaling, no rotation, and bounded source/destination rectangles. Do not advertise colorspaces until the Haiku byte-order mapping is confirmed.
5. Add safe enable programming, surface register validation, posting reads, and checked retrace completion. The disable/retirement path is now implemented, but enable/configure remains intentionally unavailable.
6. Add arithmetic/lifecycle tests, build the accelerant and kernel driver, and run on physical 8086:0412 hardware. None of those validation stages is complete yet.


## Format ABI check: Haiku colorspaces are not yet a safe sprite contract

A further ABI check blocks advertising the apparent legacy formats as Haswell sprite formats:

- Haiku's `B_YCbCr422` is documented as currently unused. Its name alone does not define the byte sequence supplied by clients, so it cannot safely be mapped to Haswell YUYV or UYVY without a producer-side contract and test vectors.
- Haiku's `B_RGB32` is documented as xRGB 8:8:8:8 stored as a little-endian 32-bit word. That yields a concrete byte layout, but it still must be matched against the Haswell sprite control's RGB-order selection and validated with a known-color scanout test before the colorspace can be advertised.
- The Intel Gen7.5 memory-format documentation lists four packed YUV 4:2:2 byte orders. That establishes hardware capabilities, not the semantics of Haiku's unused `B_YCbCr422` colorspace.

Therefore the first Haswell sprite implementation must not expose either `B_YCbCr422` or `B_RGB32` until the mapping is proven. The overlay remains unavailable on Haswell; an empty supported-colorspace list is intentional rather than an unfinished default.

## Allocation range validation

The accelerant memory helper now also validates the GART result before returning it: alignment must be zero or a power of two; the returned base must be at or above the mapped aperture base; the requested allocation must fit wholly inside the aperture; and the returned aperture offset must satisfy the requested alignment. An invalid allocation is immediately returned to the allocator and not exposed to callers. This check uses the aperture base and size published by the kernel shared-info structure, not a guessed physical address.

This validation is a prerequisite, not proof that the GART allocator's alignment contract has been hardware-tested. The 4 KiB sprite-surface alignment and 32-bit SPRSURF address range must still be checked at the sprite call site.

The alignment argument is a byte alignment, not an alignment mask: the Haiku GART allocator's aperture insertion path raises values below one page to page alignment and rounds candidate aperture addresses up to the requested alignment. Because that rounding helper requires a power-of-two alignment, the accelerant rejects non-power-of-two requests. This was checked against the Haiku GART allocator implementation, rather than inferred from legacy overlay call-site constants.


## Haswell sprite lifecycle implementation status (2026-12-02)

The accelerant now has shared sprite lifecycle metadata in `intel_shared_info`: state, selected pipe, allocation base, aperture offset, allocation size, and stride. This state is shared by primary/cloned accelerants and is protected by the existing `accelerant_lock`.

A dedicated `sprite.cpp` path implements conservative retirement:

- It accepts Pipe A, B, or C, resolves the exact `Pipe` object, requires that pipe to be enabled, rejects any other enabled pipe, and requires exactly one connected port owner. The single-active-pipe restriction is necessary because the current shared vblank semaphore does not identify its source pipe. Pipe C uses the Haswell-specific C sprite register set and is touched only after its own pipe is confirmed enabled.
- It selects the corresponding Haswell A/B sprite control and surface registers. It writes control=0, writes surface=0, and performs a posting read from the surface register.
- It waits for the shared vblank semaphore after arming the disable. A route error or retrace timeout leaves the allocation pinned; it is never freed on uncertain completion.
- After retrace, it checks the staged control/surface values and the Haswell read-only SPR_SURFLIVE register for the selected pipe. SPR_CTL/SPR_SURF reads alone are not treated as proof of active state because those registers are double-buffered; SPR_SURFLIVE reports the base currently used by scanout.
- Only after the live surface base is confirmed zero does it validate the allocation base, aperture offset, range, and 4 KiB alignment before freeing. The sprite path uses a checked graphics-memory release ioctl; if the kernel allocator reports failure, ownership metadata remains pinned rather than being cleared.
- `intel_set_display_mode()` invokes retirement while holding `accelerant_lock`, before DPMS and framebuffer changes. A retirement error aborts the modeset.
- Primary accelerant teardown invokes the same retirement path before destroying shared locks. Clones do not attempt shared hardware teardown.

Historical status at this point in the development log: this described the pre-activation implementation. It is superseded by the later “Public overlay API activation path” sections below, which connect the public Haswell overlay hooks to the native sprite program. The later path remains unbuilt and unvalidated on physical hardware.


## E-EDID and DDC/AUX implementation (2026-12-02)

The shared display DDC layer now reads the base EDID block and up to
`EDID1_MAX_EXTENSION_BLOCKS` (32) 128-byte extension blocks. Every block is
checksum-verified by the DDC reader. The base block header and EDID version
are validated before decoding. Larger extension chains are rejected with
`B_BUFFER_OVERFLOW` rather than being truncated or allowing an unbounded
stack read.

Extension addressing follows E-EDID segment/offset rules: block 1 is read
at offset 0x80 without requiring a segment-pointer device; blocks 2 and later
write the segment number to I2C slave 0x30 and use offset 0x00 or 0x80 at
EDID slave 0x50. The generic
GPIO-I2C implementation now supports write-only transactions so the segment
pointer is terminated with STOP as required. DisplayPort AUX/I2C preserves
MOT across address, offset-write, and read phases for combined EDID reads.

The decoder has a new size-aware `edid_decode_extended()` entry point. The
legacy `edid_decode()` remains base-block-only, avoiding an out-of-bounds
extension walk for older callers that supply only one 128-byte block.
CTA extension parsing validates the DTD offset, data-block lengths, and
destination capacities. CTA flags, data blocks, and detailed timings are
merged across CTA extensions within the existing `cta_info` storage limits.
The current `edid1_info` ABI retains up to eight CTA data-block records and
six detailed timings; DisplayID currently exposes its extension header
metadata, not the full DisplayID payload parser.

The Intel port EDID path now attempts its configured fallback bus even when
primary DDC/AUX setup fails, not only after an EDID transfer failure. This
matters for hybrid HDMI/DP ports whose VBT routing can expose alternate DDC
wiring.

Validation still required: compile all users of the shared DDC/EDID headers,
test base-only and multi-extension EDID fixtures (including bad checksums,
bad CTA offsets, segment transitions, and AUX DEFER/NACK), then test actual
Haswell analog, HDMI, DP, and eDP connectors. The current 32-extension cap
and limited DisplayID payload parsing are deliberate bounded-scope limits.


The segment pointer is reset best-effort before the base-block read, reset to
zero before block 1 whenever a multi-segment chain is declared, and restored
to zero after success or a failed extension read. This prevents an interrupted
multi-segment read from making a later base/block-one read address the wrong
128-byte page. The GPIO-I2C callback now supports a true write-only transaction
and validates non-null buffers for nonzero transfer lengths.

The DisplayPort AUX/I2C path now preserves MOT across the address and data
phases, honors partial byte counts, retries I2C DEFER responses with a bounded
attempt count, and returns explicit errors for NACK, invalid replies, zero
progress, and exhausted retries. This also fixes prior transfer-loop behavior
that could advance after a DEFER or fail to advance after a successful read.


## E-EDID decoder regression coverage (2026-12-02)

Added `src/tests/add-ons/accelerants/intel_extreme/EdidTest.cpp` and wired it
into the accelerants test Jamfile. The fixture exercises merging CTA data
blocks across two extensions, CTA offset-zero handling, native-DTD and
YCbCr flag extraction, one CTA detailed timing, DisplayID header metadata,
the base-block-only compatibility entry point, extension-count clamping to
the base block's declared count, and rejection of an invalid CTA DTD offset.

These are decoder-level tests: they do not exercise DDC electrical timing,
I2C segment-pointer behavior, AUX DEFER handling, or checksum validation in
the transport reader. The test target has been added to the build graph but
has not been compiled or executed in this environment.

## Haswell legacy-hook isolation and retirement correction (2026-12-02)

The Haswell legacy-overlay isolation now covers every public overlay operation, not only capability discovery. On INTEL_GROUP_HAS, buffer allocation returns NULL; buffer release, constraints, token release, and configure return B_NOT_SUPPORTED; token allocation returns NULL. This prevents a caller from bypassing the zero-channel/zero-format capability report and reaching the legacy overlay register/ring-command path. Older generations retain their existing behavior.

The sprite retirement ordering was also hardened. Before changing hardware, retirement validates the shared allocation base, aperture range, 4 KiB surface alignment, and bounded 64-byte-aligned stride, then compares SPR_SURFLIVE against the exact owned aperture offset. A mismatch leaves the plane untouched and the allocation pinned, preventing stale lifecycle metadata from disabling another owner's sprite. After a newly armed disable, the code waits for vblank and requires staged control/surface plus SPR_SURFLIVE to be zero before freeing. If a prior attempt already latched the disable but checked allocator release failed, a retry accepts the all-zero staged/live state and retries only the checked free; it does not require a second vblank. Any uncertain wait or readback leaves the allocation pinned.

The upstream i915 Haswell/Gen7 implementation was cross-checked for the programming sequence and format control construction. It programs SPRSTRIDE, SPRPOS, Haswell SPROFFSET, SPRSIZE, then SPRCTL, followed by SPRSURF and a posting read. It enables pipe CSC for Haswell and supports XRGB8888/XBGR8888 plus the four packed YUV422 byte orders. This reference confirms the sequence and hardware-side format choices; it does not establish Haiku colorspace byte layout, shared-vblank correctness, or the complete allocation and display integration contract. Therefore the Haiku overlay hooks remain disabled until those independent contracts and hardware tests are completed.

Reference implementation: Linux i915 intel_sprite.c, Haswell sprite control and update path:
https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/3c730b1041aefa2a92b96fcba9db237d28585922/drivers/gpu/drm/i915/intel_sprite.c

Current state: safe legacy-path isolation and conservative retirement are implemented; native sprite enable/configure, a public token/buffer API, reliable per-pipe vblank completion, format byte-order tests, and physical HD 4600 validation remain outstanding.

## Haswell PRM source correction and Pipe C audit (2026-12-02)

The register-level source list now points to the actual Haswell Volume 11a Display PRM, rather than relying on the older Ivy Bridge display-volume PDF as a Haswell authority:

- Haswell PRM Volume 11a: Display (2013): https://kiwitree.net/~lina/intel-gfx-docs/prm/hsw/intel-gfx-prm-osrc-hsw-display.pdf
- Intel's official Haswell PRM landing page and downloadable volumes: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2013.html

Important architectural qualification: Haswell has three display pipes (A, B, and C). Intel Volume 11a explicitly states that each display pipe has a primary plane, sprite plane, and cursor. Volume 2c then defines independent A/B/C sprite register sets. The earlier A/B-only conclusion was incorrect; the Pipe C register set is now added to the Haiku register definitions and the retirement path.

The retirement path now accepts Pipe C only when Pipe C itself is enabled, no other pipe is enabled, and exactly one connected port owns the route. This uses the documented C register set. Pipe C enable/configure, multi-pipe operation, and operation when its display power well is off remain disabled pending complete power-well sequencing and per-pipe completion handling.

The same Haswell PRM also explicitly warns that transitions from one enabled pipe to multiple enabled pipes require a plane-enable workaround: when enabling planes after the second pipe is enabled, wait at least two vertical-blank starts on the first pipe before enabling planes on the second. This is additional evidence that the current single-enabled-pipe restriction is conservative and that multi-pipe sprite support cannot be enabled merely by adding a Pipe C register selector. The relevant sequencing and arbitration must be implemented and tested as a separate step.

This source correction adds Pipe C register definitions and extends conservative retirement to an already-enabled C route. It does not advertise an overlay or implement native enable/configure. Format ABI proof, per-pipe vblank completion, watermark/bandwidth handling, full buffer replacement semantics, and physical HD 4600 validation remain outstanding.


### Pipe C register-map result — corrected from Haswell Volume 2c (2026-12-02)

The earlier A/B-only conclusion in this section is superseded by direct inspection
of Intel's Haswell-specific Volume 11a and Volume 2c PDFs.

Haswell Volume 11a states that each of the three display pipes contains a
primary plane, sprite plane, and cursor. Volume 2c explicitly defines the
Haswell Pipe C sprite register set:

- SPR_CTL_C: 0x72280
- SPR_STRIDE_C: 0x72288
- SPR_POS_C: 0x7228c
- SPR_SIZE_C: 0x72290
- SPR_SURF_C: 0x7229c
- SPR_OFFSET_C: 0x722a4

The A/B sets remain at 0x70280/0x71280 for control, with corresponding
register offsets. The C definitions are now present in
`headers/private/graphics/intel_extreme/intel_extreme.h` using the
north-plane-control register block.

Important restrictions before enabling Pipe C in runtime code:

- Volume 2c marks the Pipe C registers power off/on. The driver must verify
  and acquire the appropriate display power well before reading or writing
  these registers, and must release it according to the platform power policy.
- The current shared vblank semaphore does not identify its source pipe.
  Pipe C must not be enabled for sprite operations until per-pipe completion
  is implemented or a rigorously validated single-pipe route is enforced.
- The retirement implementation now selects the exact A/B/C register set.
  Pipe C is accepted only when Pipe C itself is enabled and the route validator
  confirms it is the only enabled pipe with exactly one connected port owner.
  This active-pipe check is also the prerequisite for touching Pipe C's
  power-well-dependent registers; no disabled Pipe C register access is made.
  This adds safe C retirement, not C enable/configure or multi-pipe support.
- The Haswell multi-pipe plane-enable workaround in Volume 11a must be
  integrated before enabling sprite planes across multiple active pipes.

Authoritative references:

- Intel Haswell Volume 11a, Display, pages 139 and 231-233:
  https://cdrdv2-public.intel.com/690989/intel-gfx-prm-osrc-hsw-display.pdf
- Intel Haswell Volume 2c, Command Reference: Registers, SPR_CTL pages 731-736,
  SPR_STRIDE pages 737-738, SPR_POS pages 739-740, SPR_SIZE pages 741-742,
  SPR_SURF pages 747-748, and SPR_OFFSET pages 751-752:
  https://cdrdv2-public.intel.com/690873/intel-gfx-prm-osrc-hsw-commandreference-registers_0.pdf

This correction establishes the Pipe C register map from the correct Haswell
manual. The retirement path now supports Pipe C only for an already-enabled,
unambiguous single-pipe route. Native sprite enable/configure, multi-pipe
operation, power-well sequencing for a disabled pipe, and hardware validation
remain outstanding.


## Native sprite descriptor validation foundation (2026-12-02)

Added `sprite_validation.h` with a side-effect-free validator for a linear,
unscaled, unrotated Haswell sprite descriptor. It deliberately does not map
Haiku `color_space` values to hardware formats; the caller must establish
that client-memory layout contract separately.

The validator checks:

- Nonzero aperture/allocation and nonzero sprite/pipe dimensions.
- A recognized internal RGBX8888 or packed YUV422 descriptor format; YUV422
  requires an even source width.
- Allocation base at or above the graphics aperture, non-wrapping
  aperture/allocation address intervals, 4 KiB surface alignment,
  aperture-relative offset representable by the surface register, and the
  complete allocation contained in the aperture.
- Linear stride at least as large as the visible row, 64-byte aligned, and no
  greater than 16 KiB (the unscaled Haswell limit).
- Width/height encodable by the 12-bit zero-based SPR_SIZE fields and the
  complete sprite rectangle contained in the pipe source area.
- The final visible byte of the last row contained in the allocation, using
  64-bit arithmetic to avoid overflow.

Added `SpriteValidationTest.cpp` and wired it into the accelerants test
Jamfile. Fixtures cover valid RGBX8888 and even-width YUV422 descriptors,
unsupported/odd-width formats, aperture ownership and bounds, surface
alignment, truncated allocation, wrapped aperture ranges, invalid stride, pipe-boundary overflow,
field-width overflow, and zero dimensions.

Added a scalar-only public-overlay request validator alongside the
descriptor validator. It accepts only a conservative 1:1 request: no scaling,
negative placement, clipping offsets, color-key/filter/mirror feature flags,
or source/destination rectangles outside their buffer/pipe bounds. It returns
the source and destination rectangles for a future native sprite adapter.
Regression cases cover accepted geometry, source/destination mapping, scaling,
negative placement, clipping, feature flags, and buffer/pipe bounds.

This is a pure validation primitive only. It is not yet called by a public
overlay hook and does not program MMIO. The test target has been added but
has not been compiled or executed in this environment. In particular, the
Haiku colorspace byte-order mapping, sprite watermark/bandwidth requirements,
pipe-specific vblank completion, and Pipe C power-well handling remain
unresolved before any native sprite can be advertised.


## Haswell sprite activation gate: watermarks, arbitration, and power well (2026-12-02)

A further audit of the Haswell Volume 11a Display PRM and the companion
Display Watermark Guide confirms that descriptor validation and a safe
retirement path are not sufficient to activate a sprite plane.

The PRM states that display watermarks control display-to-memory request
timing and must be programmed according to the separate watermark
programming guide. It also requires watermark levels to be enabled from the
bottom up: LP3 cannot be enabled unless LP2 is enabled, and LP2 cannot be
enabled unless LP1 is enabled. When multiple pipes are enabled, low-power
watermark values must be calculated for each pipe and the worst-case value
programmed. The watermark guide further calculates the primary, sprite, and
cursor plane contributions against the applicable memory latency and
maximum watermark fields. The current Haiku Haswell path does not implement
these calculations or program the Haswell WM_PIPE / WM_LP / WM_LP_SPR
register set. A fixed or copied watermark value is not an acceptable
substitute.

The PRM also lists ARB_CTL and ARB_CTL2 changes as pipe-wide mode-set
triggers while any primary, sprite, or cursor plane is enabled. Plane
activation therefore cannot be treated as an isolated register write:
arbitration state and the multi-pipe enable sequence must be part of a
coordinated display transaction. The PRM's single-to-multiple-pipe workaround
requires two vertical-blank starts on the first pipe before enabling planes
on the second pipe when the second pipe is enabled first.

Power-well handling is likewise a first-class prerequisite. The PRM says
register accesses to a powered-down display power well complete but writes
are dropped and reads return zero. It specifies that power-well requests
from all sources are ORed together, so a driver must not disable a well
while another display resource still depends on it. The mode-set sequences
require requesting the well and polling its state with a bounded timeout
before touching dependent resources. An enabled pipe is evidence that the
display path is in use, but it is not a substitute for a driver-owned
power-well request/reference protocol when the driver changes power state.

Consequences for this branch:

- Haswell sprite enable/configure remains disabled. No format, geometry, or
  buffer-lifetime validator can compensate for missing watermark and
  arbitration programming.
- Do not change ARB_CTL / ARB_CTL2 while any plane is enabled outside a
  complete PRM-compliant mode-set transaction.
- Do not add a guessed fixed watermark value. Implement the Haswell
  watermark calculations from the official Display Watermark Guide, including
  all active pipes and primary/sprite/cursor fetch contributions, before
  enabling a sprite.
- Implement shared power-well acquisition/reference counting and status
  polling before extending Pipe C or any other power-well-dependent access.
  Never release a well that another pipe, port, plane, or client still needs.
- Add tests for watermark arithmetic, field saturation/rejection, LP-level
  enable ordering, multi-pipe worst-case selection, and power-well timeout
  behavior. Then validate with register traces and physical HD Graphics 4600
  hardware.

Authoritative Haswell references:

- Volume 11a, Display, sections "Display Arbitration", "Display Watermarks",
  "Display Power Well", "Sprite Plane", and "Mode Set Triggers":
  https://cdrdv2-public.intel.com/690989/intel-gfx-prm-osrc-hsw-display.pdf
- Volume 11b, Display Watermark Guide:
  https://cdrdv2.intel.com/v1/dl/getcontent/690992

This audit does not enable new hardware behavior. It tightens the completion
criteria: native sprite support is not complete until watermark, arbitration,
power-well, per-pipe completion, public API integration, and hardware
validation are implemented together.

### Watermark formula and register-level implementation requirements

The Haswell Volume 11b guide supplies two calculation methods, not a single constant. In 64-byte cache-line units:

- Method 1: `ceil((pixel_rate_MHz * source_bytes_per_pixel * memory_latency_us / 64) + 2)`.
- Method 2: `ceil(((floor(memory_latency_us / line_time_us) + 1) * source_width_pixels * source_bytes_per_pixel / 64) + 2)`.
- Sprite planes use the lesser of Method 1 and Method 2 for both WM_PIPE and WM_LP* levels. Primary and cursor planes have different method selection.
- Line time is `pipe_horizontal_total_pixels / pixel_rate_MHz`.
- Pixel rate must be adjusted for progressive-fetch/interlace and panel-fitter downscaling exactly as described in the guide. Multiple refresh rates use the fastest pixel rate and smallest line time.
- With multiple pipes, calculate each enabled plane and level separately, program each pipe's WM_PIPE, and consolidate LP results by selecting the maximum per plane across all enabled pipes.
- WM_PIPE maximums are 127 entries for primary and sprite and 63 for cursor. Exceeding a WM_PIPE maximum means the display configuration is unsupported; it is not safe to clamp the result.
- LP maximums depend on active pipe count, sprite enable, and WM_MISC data buffer partitioning. The guide's single-pipe and multi-pipe tables differ; the implementation must select the correct table and partition before deciding which LP levels can be enabled.
- Memory latency values come from SSKPD at MCHBAR 0x5D10 (also GTTMMADR 0x145D10); the level-0 field has old/new encodings. Do not hard-code them.
- Sprite low-power values have dedicated WM_LP*_SPR registers in addition to the packed primary/FBC/cursor WM_LP* registers.

The guide warns that incorrect watermark programming can cause screen corruption, and that memory-controller configuration needed for low-power operation is outside the guide and is expected from BIOS MRC. A future implementation must therefore preserve firmware-established memory-controller configuration and validate the observed SSKPD/WM_MISC state before changing watermark registers.

No watermark calculator or register writer has been added in this commit. These formulas are captured here to prevent a future implementation from substituting the older SNB/IVB sprite watermark algorithm or guessed latencies for Haswell's documented calculations.

## Pure Haswell sprite watermark calculator (2026-12-02)

Added `haswell_watermark.h` with side-effect-free Method 1 and Method 2 arithmetic for the Gen7.5 sprite plane. Inputs are the already-adjusted pipe pixel rate in kHz, pipe horizontal total, sprite source width, source bytes per pixel, and the selected SSKPD memory latency in 0.1 microsecond units. The helper returns both method results and their minimum, in 64-byte cache-line units. Multiplication is checked for 64-bit overflow. A separate predicate rejects a selected WM_PIPE sprite value above the documented maximum of 127; it never clamps an unsupported mode.

The formulas are translated from Haswell Volume 11b:

- Method 1: `ceil(pixel_rate_kHz * cpp * latency_0.1us / 640000) + 2`.
- Method 2: `ceil((floor(latency_0.1us * pixel_rate_kHz / (10000 * htotal)) + 1) * source_width * cpp / 64) + 2`.
- Sprite WM_PIPE and WM_LP* use `min(Method 1, Method 2)`.

Added `HaswellWatermarkTest.cpp` and wired it into the accelerants test Jamfile. Tests include Intel's published Method 1 and Method 2 numerical examples, invalid zero inputs, checked arithmetic overflow, minimum-method selection, and rejection above the WM_PIPE sprite maximum.

This is a calculation primitive, not a complete watermark subsystem. The caller must apply PF-ID and panel-fitter pixel-rate adjustments, decode the correct SSKPD memory latency (including the New WM0 versus Old WM0 selection), compute primary and cursor values, evaluate the WM_MISC data-buffer partition and active-pipe-dependent LP maxima, consolidate LP values across active pipes, select the correct LP memory-level mapping, and program the per-pipe WM_PIPE / WM_LINETIME plus WM_LP* and WM_LP*_SPR registers in the documented enable order. No watermark MMIO writes or runtime call sites are added. The tests are wired into the build graph but have not been compiled or executed in a Haiku build environment.

Intel source: Haswell Volume 11b, sections Watermark Calculations (pages 6-8), Watermark Maximum Value (pages 10-11), Watermark Mappings (pages 12-13), Pixel Rate Adjustments (pages 14-15), Multiple Pipes (page 16), Memory Values (pages 17-18), and Display Low Power Configuration Requirements (pages 19-20): https://cdrdv2.intel.com/v1/dl/getcontent/690992

### Watermark input decoding and line-time helpers

The pure helper now also:

- Applies progressive-fetch/interlace doubling and the two independent panel-fitter downscale ratios using exact rational reduction and checked 64-bit multiplication. It rounds the final adjusted pixel rate upward so the watermark input is not underestimated. Upscaling does not reduce the base pixel rate.
- Decodes SSKPD WM0 through WM4 into 0.1 microsecond units. New WM0 [63:56] takes precedence when nonzero; otherwise Old WM0 [3:0] is used. WM1 [11:4], WM2 [19:12], WM3 [28:20], and WM4 [40:32] are converted from 0.5 microsecond units by multiplying by five.
- Computes WM_LINETIME in 0.125 microsecond units from the unadjusted pixel rate and horizontal total, using round-to-nearest consistent with the Haswell i915 implementation. It rejects values outside the 9-bit field. Multiple-refresh-rate aggregation remains a caller responsibility and must select the smallest line time.

A zero SSKPD latency is treated as missing/invalid rather than as a valid zero-latency configuration. The calculator returns an error for it; the caller must not program a fabricated guard-only watermark. Regression coverage now includes Intel's numeric formula examples, PF-ID and panel-fitter adjustments, SSKPD field extraction and WM0 fallback, line-time rounding/field bounds, arithmetic overflow, and WM_PIPE maximum rejection. These tests remain unexecuted in a Haiku build environment.

### Low-power watermark maximum table helper

Added a pure selector for the Volume 11b low-power watermark maxima. It accepts one to three active pipes, sprite enablement, and the WM_MISC data-buffer partition. For one pipe with sprites enabled, partition 1:2 yields primary/sprite maxima 384/384, while partition 5:6 yields 128/640; with sprites disabled the primary maximum is 768. For multiple pipes, sprite-enabled maxima are 128/128 for primary/sprite, and sprite-disabled primary maximum is 256. Cursor maxima are 255 for one pipe and 64 for multiple pipes; FBC maximum is 15 lines. Invalid pipe counts and partition values are rejected. The helper compares values to maxima without clamping.

The test suite covers each table branch and invalid configurations. This helper selects the documented maximum table only; it does not yet choose the best WM_MISC partition, compute primary/cursor/FBC values, merge LP results across pipes, or map SSKPD levels to WM_LP1/2/3. Those steps remain required before register programming.

### WM_LP level selection and latency-field encoding

Added a pure low-power register-selection helper. The caller supplies whether each SSKPD level fits after evaluating every enabled plane on every active pipe against the selected partition's maximum. The helper rejects an unsupported WM_PIPE level 0 and enables LP1, LP2, and LP3 strictly in order. If level 4 fits, LP2 maps to level 3 and LP3 to level 4; otherwise LP2 maps to level 2 and LP3 to level 3. An LP level is left disabled if its selected level does not fit or its SSKPD latency is zero.

The helper also distinguishes raw SSKPD values used in the WM_LP latency register from the converted 0.1us values used in the arithmetic. It writes the raw selected SSKPD latency value for Haswell A-step and twice that value for B-step and later, rejecting a value that cannot fit the 7-bit latency field and disabling that level and deeper levels rather than truncating it. A separate decoder exposes raw SSKPD register values; the existing latency decoder converts WM1-WM4 to 0.1us units for watermark calculations.

Tests cover both stepping encodings, level-4-dependent level mapping, bottom-up enable dependencies, missing latency, unrepresentable latency fields, and WM_PIPE rejection. Stepping identification and integration with a real SSKPD read are not yet implemented; no WM_LP register writes are performed.

### Primary, cursor, and FBC calculations

The arithmetic layer now exposes the common Method 1/Method 2 pair and applies the plane-specific Haswell selection rules:

- Primary WM_PIPE uses Method 1; primary WM_LP* uses the lesser of Methods 1 and 2.
- Sprite WM_PIPE and WM_LP* use the lesser of Methods 1 and 2.
- Cursor WM_PIPE and WM_LP* use Method 2.
- The optional FBC watermark uses `ceil(primary_watermark * 64 / (source_width * cpp)) + 2`.

The raw SSKPD decoder is separate from the calculation-latency decoder: the former preserves native WM1-WM4 field values for the WM_LP register latency field, while the latter converts WM1-WM4 from 0.5us to 0.1us units for the arithmetic. The LP selector applies the A-step direct value versus B-step-and-later doubled value rule and rejects values outside the 7-bit register field. Regression tests include Intel's FBC example and the primary/cursor method selection.

This completes the side-effect-free formula and selection primitives for individual planes and LP level mapping. It does not complete a system-wide watermark state builder: the driver still needs to collect the actual mode/plane inputs for every active pipe, evaluate both data-buffer partitions where applicable, choose the supported partition, merge LP maxima across pipes, read and validate SSKPD and WM_MISC, identify stepping, and program the correct per-pipe and global registers in the required display transaction. No runtime path consumes these helpers yet.

The LP selector also treats level 4 as unavailable when its selected raw latency is zero or cannot be represented in the 7-bit WM_LP latency field. In that case it uses the documented level-2/level-3 mapping instead of selecting level 3/4 and truncating the latency. Regression coverage exercises this fallback.

### WM_MISC partition candidate selection

Added a pure candidate selector for the single-active-pipe, sprite-enabled case where Haswell permits evaluating both WM_MISC data-buffer partitions. It chooses the candidate with the deepest enabled low-power watermark level; if both reach the same level, it prefers the candidate retaining FBC watermarks, then defaults to the 1:2 partition. This matches the upstream Haswell i915 result-selection policy. The helper deliberately does not evaluate the 5:6 partition for multi-pipe modes or when sprites are disabled. The WM_MISC bit-0 encoding is 0 for 1:2 and 1 for 5:6; the register writer must preserve unrelated bits and perform this change only as part of a full watermark/display transaction. Tests cover depth selection, FBC tie-break, default tie-break, and partition eligibility.


### System-wide watermark state calculator

Added `haswell_watermark_state.h` as a pure state builder above the individual formula helpers. The input is a scalar snapshot of up to three active pipes, including pixel clock, horizontal total, source/fitter geometry, primary plane format width, optional sprite and cursor geometry, optional FBC state, decoded raw SSKPD values, and Haswell stepping.

The calculator now:

- Rejects an empty or malformed active-pipe snapshot.
- Applies the adjusted pixel rate independently to each active pipe while calculating WM_LINETIME from the unadjusted pixel rate.
- Calculates primary, sprite, and cursor WM_PIPE values per pipe and rejects values above the respective hardware limits without clamping.
- Calculates all five memory-latency levels for every enabled plane, then consolidates the largest requirement across all active pipes.
- Evaluates the 1:2 and 5:6 partition limits, with the 5:6 candidate eligible only for a single active pipe with a sprite.
- Selects LP1/LP2/LP3 using the existing bottom-up and WM3/WM4 mapping rules.
- Keeps optional FBC overflow or unrepresentable FBC arithmetic from invalidating otherwise usable LP watermarks.

Added `HaswellWatermarkStateTest.cpp` and wired it into the test Jamfile. Its cases cover empty configurations, per-pipe WM_PIPE and line-time output, multi-pipe LP aggregation, selection of the 5:6 partition when sprite depth requires it, and FBC-only overflow handling.

This state builder is deliberately not connected to the modeset path yet. The current accelerant does not expose a trustworthy complete snapshot of per-pipe primary/sprite/cursor/FBC state, and the Haswell SSKPD/WM_MISC/WM register transaction has not been implemented. It must not be treated as permission to program watermark registers. In particular, the input must come from validated live mode and plane state; guessed values or the shared single-mode field are not sufficient for multi-head operation. The tests are wired but have not been compiled or run in a Haiku build environment.


### Haswell watermark register image and transaction plan

Added `haswell_watermark_registers.h` with the Haswell register offsets and checked field encoders. The offsets are the raw GTTMMADR offsets from Intel Volume 11b; a runtime caller using this accelerant's `read32()/write32()` accessors must encode them in the north-shared register block rather than treating the raw offsets as flat register-block addresses.

Register map:

- WM_PIPE A/B/C: `0x45100`, `0x45104`, `0x45200`.
- WM_LP1/2/3: `0x45108`, `0x4510c`, `0x45110`.
- WM_LP1/2/3_SPR: `0x45120`, `0x45124`, `0x45128`.
- WM_MISC: `0x45260`, partition selector in bit 0 (1:2 = 0, 5:6 = 1).
- WM_LINETIME A/B/C: `0x45270`, `0x45274`, `0x45278`.
- ARB_CTL: `0x45000`, bit 15 disables the FBC watermark.

The encoder enforces WM_PIPE primary/sprite/cursor limits of 127/127/63; WM_LP latency/FBC/primary/cursor field widths of 7/4/11/8 bits; and the Haswell sprite LP payload width of 10 bits. It preserves unrelated WM_MISC, ARB_CTL, and WM_LINETIME fields. Disabled LP payloads are emitted as zero, not stale watermark data.

The register-image builder combines the system-wide calculator result with current WM_MISC, ARB_CTL, and WM_LINETIME values. A separate pure write-plan builder orders the register writes as follows: disable LP3, LP2, LP1; update WM_MISC; update active-pipe WM_PIPE and WM_LINETIME; write sprite LP payloads; write LP payloads with enable clear; update ARB_CTL's FBC-disable bit; then enable LP1, LP2, LP3 bottom-up. The write plan is a proposal for the runtime transaction, not an MMIO writer. The PRM requires bottom-up LP enable dependencies and says FBC watermark overflow should disable FBC watermarks via ARB_CTL bit 15 rather than suppressing LP levels.

Added `HaswellWatermarkRegisterTest.cpp` for field packing, overflow rejection, reserved/unrelated-bit preservation, disabled payload clearing, register-image construction, and transaction ordering. The test is wired into the Jamfile but has not been compiled or executed in Haiku.

The runtime transaction is still intentionally absent. Before using this plan, the driver must obtain a complete live snapshot of active pipes and planes, read SSKPD through the correct MCHBAR/GTTMMADR path, identify stepping, validate display power-well state, hold the accelerant lock, and integrate the transaction into the full Haswell modeset/plane enable sequence. Do not call this a completed hardware watermark implementation until those steps and hardware validation are done.

Intel references: Haswell Volume 11b, watermark calculations/mappings/LP requirements (pages 6-20), and Volume 11a, Display Watermarks and Display Power Well (page 189): https://cdrdv2-public.intel.com/690992/intel-gfx-prm-osrc-hsw-displaywatermark_guide.pdf and https://cdrdv2-public.intel.com/690989/intel-gfx-prm-osrc-hsw-display.pdf


### Sprite register-program image

Added `haswell_sprite_program.h` as the next layer above descriptor validation. It builds the exact Haswell A/B/C sprite register sequence without performing MMIO:

1. SPR_STRIDE
2. SPR_POS
3. SPR_OFFSET
4. SPR_SIZE
5. SPR_CTL
6. SPR_SURF (arming write; posting-read register)

The disable plan writes SPR_CTL=0 followed by SPR_SURF=0. The builder supports explicit RGBX8888 channel order and all four YUV422 byte orders, but does not decide whether a Haiku `color_space` is byte-compatible with one of those hardware formats. The caller must establish that mapping. The builder emits linear, unscaled, unrotated, zero-source-offset programs only; it does not claim support for crop offsets, scaling, rotation, tiled surfaces, color keying, or clipping.

The control word includes the Haswell sprite enable, sprite gamma, pipe CSC, and selected format/order bits. The size word uses the documented 12-bit width and height minus-one fields. Surface address remains the aperture-relative allocation base, which the descriptor validator requires to be 4 KiB aligned.

Added `HaswellSpriteProgramTest.cpp` for A/B/C register routing, RGBX/YUV format control, explicit byte order, size/position packing, surface-last ordering, invalid pipe/format rejection, and disable ordering. It is wired into the test Jamfile but has not been compiled or run.

Also corrected `Pipe::Enable()` so the old CPT default watermark constants are not written on Haswell. Haswell uses the Gen7.5 WM_PIPE A/B/C registers in the north-shared block; the legacy constants in the older path are not substitutes for those registers.

This still does not enable sprite scanout. The runtime must connect the register image to a lifetime-safe overlay buffer object, confirm the relevant display power well (especially Pipe C), hold the shared accelerant lock, wait for the surface update to latch, verify SPR_SURFLIVE, and retire the buffer only after confirmed disable. The public overlay API continues to advertise zero Haswell channels until those runtime ownership and integration steps are complete.


### Display power-well guard for sprite retirement

Added `haswell_power_well.h` to decode the Haswell global display power-well state in `PWR_WELL_CTL2`. The global display well uses index 15: request bit 31 and state bit 30. `validate_sprite_route()` now checks the state bit before reading pipe or sprite registers. If the well is off, retirement fails closed and keeps the sprite allocation pinned; it does not assume that an enabled pipe proves register access is live.

The helper is read-only. It does not acquire the driver's power-well request bit or implement power-well reference counting. The active display pipe/firmware must keep the well powered for the guarded operation; the driver still needs a proper request/release lifecycle before it can claim full power-well ownership. Added `HaswellPowerWellTest.cpp` for request/state bit decoding and wired it into the Jamfile.


### FBC eligibility across selected LP levels

The system-wide watermark calculator now evaluates FBC representability against the LP levels each partition candidate would actually enable. An overflow at an unavailable or unselected deeper latency level no longer disables FBC for a shallower valid selection. The 1:2 and 5:6 candidates receive independent FBC eligibility values for the partition tie-break; after selection, only the chosen candidate controls ARB_CTL's FBC watermark-disable state. A regression case covers a WM4 FBC overflow where WM4 itself is not eligible for LP3, while the selected LP1/LP2/LP3 levels remain FBC-representable. This remains pure calculation/test code and has not been built or run on Haiku.


### Haswell global display power-well request helpers and runtime request

The power-well helper includes pure request/release value builders for the
driver's request bit (global well index 15, bit 31), preserving all other
request and state bits. Tests verify bit placement, idempotent request
setting, selective release, and that register access eligibility depends on
the state bit rather than the request bit alone.

The sprite retirement path now performs runtime acquisition before querying
pipe state or touching sprite registers. It sets the driver request in
`HSW_PWR_WELL_CTL2`, performs a posting read, and polls the global-well
state bit (bit 30) with a bounded 1 ms software timeout. The timeout is a
conservative accelerant guard, not an Intel PRM timing requirement. The
request ownership marker is stored in shared `intel_shared_info` under the
existing `accelerant_lock`, so primary and cloned accelerants observe the
same state. A request bit without the state bit is never treated as proof
that the well is ready.

If the state bit does not assert before timeout, retirement fails closed and
leaves the sprite allocation pinned. The request is intentionally retained
after sprite retirement: disabling the sprite does not prove that the primary
display pipe and other display-engine functions no longer need the global
well. A safe release point requires a complete display shutdown sequence and
is not yet implemented. Do not interpret this change as full display power
management or a complete power-well reference-counting implementation.

The register address and request/status tuple were cross-checked against
upstream i915 definitions: `HSW_PWR_WELL_CTL2` at 0x45404, with driver
request and state bits in the pair for global well index 15. This runtime
change has not been compiled or tested on hardware.


### Explicit Haiku sprite source-format mapping

Added `haswell_sprite_format.h` to map only source formats whose memory byte
order is specified by Haiku and has an unambiguous Haswell sprite equivalent:

- `B_RGB32`: Haiku documents little-endian B,G,R,X storage. The mapping uses
  the Haswell 32-bit BGRX sprite format with the RGB-order selector clear.
- `B_YCbCr422`: Haiku documents Y0,Cb0,Y1,Cr0 storage. The mapping selects
  the Haswell YUYV 4:2:2 order.

Other color spaces, including 16-bit RGB, big-endian RGB32, B_RGBA32, and
B_YUV422, are rejected rather than inferred from their nominal bit depth.
This is deliberately conservative; support can be widened only after the
exact Haswell SPR_CTL format and channel mapping is checked and tested.

Added `HaswellSpriteFormatTest.cpp` and wired it into the test Jamfile.
The format mapping is a pure helper only: it is not yet connected to public
overlay allocation/configuration or the runtime sprite-enable path. Tests
have not been compiled or run.

References: Intel Haswell Volume 11a, Sprite Plane source-format mapping
(pages 232-233), and Haiku `headers/os/interface/GraphicsDefs.h` color-space
definitions. Intel's PRM identifies the YUYV byte mapping and the BGRX/RGBX
32-bit sprite channel layouts; Haiku defines the two byte sequences used
above.

The format header also provides
`haswell_build_sprite_program_for_color_space()`. It composes the verified
color-space mapping with descriptor validation and register-image generation,
overwriting the descriptor format from the color-space result. This prevents
callers from accidentally pairing a buffer's declared color space with
inconsistent hardware format bits. Tests cover the resulting RGBX/BGRX and
YUYV control words and rejection of unsupported formats.


### Source-offset safety boundary

The overlay-request validator now rejects nonzero `view_x` or `view_y`.
The current register-image builder programs `SPR_OFFSET=0`; previously the
request validator could accept a nonzero source origin even though the
program builder did not encode it. This mismatch could display the wrong
portion of a buffer. The request is now rejected until source-offset
programming is implemented and tested. Regression tests cover both axes.


### Sprite update latch verification

Added `haswell_sprite_program_is_latched()` as a pure predicate for the
runtime enable path. It accepts a program only when the staged control
register has the sprite enable bit set, the staged surface equals the
programmed aperture-relative surface, and the read-only live-surface register
reports that same surface. This intentionally does not accept staged
SPR_CTL/SPR_SURF readback alone as proof of activation: Intel documents the
sprite plane registers as double-buffered and identifies the live surface
register separately.

Regression tests cover the successful latch, a live-surface mismatch, a
staged-surface mismatch, and a disabled staged control word. The helper is
not yet wired into an enable/configure path; Haswell overlay allocation and
configuration remain disabled, and this test has not been compiled or run.


### Checked sprite backing-store layout

Added `haswell_compute_sprite_allocation_layout()` to calculate the allocation
that a future native configure path must request. It accepts only the already
verified `B_RGB32` and `B_YCbCr422` mappings, enforces the 4096-pixel
dimension limit and even packed-YUYV width, rounds row stride up to the
hardware's 64-byte boundary, enforces the 16 KiB unscaled stride limit, and
rejects allocation sizes that cannot fit the 32-bit graphics-memory ioctl.

The helper returns stride and total allocation size; the caller must still
request a 4 KiB-aligned graphics allocation, validate the returned aperture
range, initialize/copy pixels, and build the descriptor from the actual
allocator result. It does not allocate memory or program hardware. Tests
cover 1080p RGB, padded RGB rows, packed YUYV, odd YUYV width, maximum stride,
oversized width, and unsupported formats. They have not been compiled or run.


### Shared activation reservation states

The shared sprite lifecycle now includes explicit `ALLOCATING` and
`PROGRAMMING` states. Their numeric values are appended after the existing
`DISABLED`, `ACTIVE`, `DISABLING`, and `PINNED` values to preserve the
existing shared-info state encodings.

The pure transition helpers require the caller to hold
`intel_shared_info::accelerant_lock`. They enforce this protocol:

1. Reserve only from `DISABLED`.
2. Move to `ALLOCATING` before requesting a graphics allocation.
3. Move to `PROGRAMMING` only after the allocation is owned and validated.
4. Roll back to `DISABLED` only when failure occurs before MMIO can expose
   the allocation to scanout.
5. After any potentially visible MMIO write, failure moves to `PINNED`;
   the allocation must be retired through the verified disable path.
6. Publish `ACTIVE` only after the hardware latch has been confirmed.

Sprite retirement now returns `B_BUSY` while activation is in either
intermediate state. This prevents teardown or mode changes from treating an
in-progress activation as an active or disabled plane.

A standalone regression test covers reservation exclusion, rollback,
pre-MMIO versus post-MMIO failure, active publication, and retirement
eligibility. The test is registered in the accelerant test Jamfile but has
not been compiled or executed. The helpers were subsequently integrated into
the runtime activation path described below.

The rollback helpers also require proof that an owned allocation was released
before returning the shared state to `DISABLED`. If the graphics allocator
cannot confirm the free, the lifecycle remains reserved/pinned; a failed
pre-MMIO attempt is not permission to lose track of an allocated buffer.


### Public overlay API: conservative sprite activation path

The Haswell overlay hooks now route through the native Gen7.5 sprite code and
never enter the legacy overlay register/ring path. The API advertises one
sprite channel and only the two explicitly mapped formats: `B_RGB32` and
`B_YCbCr422`. Supported features remain zero.

The Haswell buffer allocator calculates the checked 64-byte stride and total
size, requests a 4 KiB-aligned non-reserved graphics-aperture allocation,
validates the allocator's aperture range, initializes the buffer to zero,
and publishes both CPU and physical aperture addresses. The private overlay
object retains the allocation size and an ownership marker. Release validates
that object, disables scanout through the verified retirement path if it is
currently active, and frees the allocation only after the allocator confirms
the release.

The configure path currently accepts only one connected display owner on one
enabled A/B/C pipe, and only a 1:1, unclipped, unkeyed, unfiltered,
unmirrored rectangle. It validates the caller buffer's CPU/DMA addresses,
aperture offset, allocation range, stride, color-space mapping, and geometry.
It reserves the shared lifecycle slot, requests the display power well,
publishes ownership metadata before MMIO, writes the six-register sprite
program with `SPR_SURF` last, waits for vblank, and checks staged control,
staged surface, and `SPR_SURFLIVE` before publishing `ACTIVE`.

A repeated configure of the same active buffer first disables and verifies
the old rectangle, then programs the new one. A different buffer cannot
replace an active owner. A null window or view hides the sprite but retains
the client-owned allocation so it can be configured again. Mode changes and
accelerant teardown likewise stop scanout without freeing the client's
buffer; only the overlay-buffer release hook frees it.

Any failure after sprite MMIO may have exposed the allocation leaves the
buffer pinned in shared state. The public API returns the failure rather than
claiming activation. The path has not yet been compiled or run on Haswell
hardware. Cache-coherency behavior for CPU writes into the GART mapping,
real-world RGB/YUYV test patterns, power-well sequencing, multi-pipe routing,
and vblank-source attribution still require platform validation. Until those
checks pass, this is an experimental conservative path, not a declaration of
production-ready overlay support.


### Public overlay API activation path

The Haswell accelerant now exposes one native sprite-backed overlay channel
with only the explicitly mapped `B_RGB32` and `B_YCbCr422` formats. The
legacy overlay engine remains isolated. Feature reporting is zero, and the
constraints callback advertises only 1:1 presentation with no scaling.

Buffer allocation uses the checked 64-byte stride calculation and requests a
4 KiB-aligned, non-reserved GART allocation. The overlay object retains
allocator ownership; the sprite lifecycle only borrows the allocation while
it is scanned out. Release first retires an active sprite, then separately
checks the allocator free result.

The configure path validates the overlay token, buffer ownership marker,
aperture-relative CPU address, DMA address, allocation range, stride, pipe
route, source/destination geometry, and supported pixel format. Replacing an
active buffer now completes a verified disable/latch transaction before
publishing the new buffer metadata. The new surface is published as active
only after the programmed surface and `SPR_SURFLIVE` agree after vblank.

A null window or view uses the hide transaction; it does not free the client
buffer. Releasing the overlay token also hides the sprite before releasing
the channel. Mode changes and accelerant teardown continue to use retirement
without freeing client-owned overlay buffers.

This is a conservative first native API path: exactly one connected display
pipe, one connected port owner, no clipping, no scaling, no rotation, and no
overlay features. Pipe C still depends on the global display power well being
available. No hardware test or Haiku build has yet validated these operations.


The runtime activation work supersedes the earlier status notes above that
described enable/configure as unavailable. The public overlay hooks are now
connected to the conservative sprite path. Sprite hide, modeset retirement,
and accelerant teardown clear verified scanout ownership but preserve the
client-owned allocation; the explicit overlay-buffer release hook performs
the allocator free. This distinction prevents a modeset from invalidating a
buffer that the overlay client still owns.

Before both enable and disable latch waits, the path drains queued vblank
semaphore notifications after the surface posting read. This prevents a
previously queued retrace from being mistaken for the update's completion.
The shared semaphore still does not identify its pipe, so operation remains
restricted to one enabled pipe and one connected port owner. A successful
build and physical hardware run are still outstanding.

The post-vblank activation check requires an exact readback match for the
staged sprite control word, the staged surface address, and
`SPR_SURFLIVE`. A correct live surface alone is not enough to publish
`ACTIVE` if the staged format/control image differs from the intended
program.


### Haswell hardware cursor: ARGB cursor plane

The Haswell accelerant now has a separate native cursor path for the dedicated
per-pipe cursor plane. It does not use the sprite plane or the legacy
two-colour cursor register bank. The accelerant exports Haiku's
`B_SET_CURSOR_BITMAP` hook for full-color cursors and retains
`B_SET_CURSOR_SHAPE` as a compatibility path for legacy monochrome cursors.
The bitmap path accepts `B_RGBA32`, `B_RGBA32_BIG`, `B_RGB32`, and
`B_RGB32_BIG`, converting each to the hardware's ARGB byte order. The implementation supports cursor pipes A,
B, and C and selects the currently enabled pipe from the accelerant's pipe
objects. It deliberately refuses an ambiguous multi-pipe route because the
shared vblank semaphore does not identify which pipe generated a notification.

The kernel reserves an 88 KiB GART allocation and selects a 64 KiB-aligned
24 KiB subrange within it for Haswell: 16 KiB for the 64x64x32bpp ARGB surface
plus two additional 4 KiB PTEs after the displayed surface, following the
Haswell PRM VT-d workaround. The subrange is aligned relative to the GGTT
aperture base, not merely by aligning the CPU virtual pointer. Unlike the
legacy cursor allocation, this allocation does not require physically
contiguous pages: the GART binds its pages into the GGTT. The accelerant
computes the graphics address as the surface's offset from the mapped aperture
base, validates the complete 24 KiB range and 64 KiB alignment,
and programs that GGTT offset into CUR_BASE. The CPU physical address of the
backing pages is not used as the cursor graphics address.

The register banks are encoded as CUR_CTL/CUR_BASE/CUR_POS offsets 0x70080,
0x70084, and 0x70088 for pipe A; 0x71080, 0x71084, and 0x71088 for pipe B;
and 0x72080, 0x72084, and 0x72088 for pipe C. The cursor mode is the 64x64
ARGB mode (0x27), with the Haswell cursor gamma-enable and pipe-CSC-enable
bits set in CUR_CTL. CUR_BASE is written last to arm the staged cursor
control/position update. The cursor image is stored as a linear 64x64 ARGB
surface, and a write-combining store fence is issued before the base update.

The legacy `B_SET_CURSOR_SHAPE` AND/XOR masks are converted to transparent,
opaque black, and opaque white pixels. The legacy destination-invert operation
cannot be represented by the ARGB cursor plane and currently maps to opaque
white. This limitation does not affect full-color `B_SET_CURSOR_BITMAP` images.
Hotspot handling uses independent X and Y offsets. Position encoding uses
the Haswell register's distinct X/Y magnitude and sign fields, and the
cursor is disabled when it is wholly outside the active pipe source bounds
or would violate the documented edge-clipping restriction.

Before cursor MMIO, the path requests and confirms the shared Haswell display
power well, which is required for the B/C cursor register banks. For a visible
cursor, retirement writes zero to CUR_BASE, drains stale shared-vblank
notifications, waits for a subsequent vblank, and checks CUR_SURFLIVE for zero
before the surface can be overwritten. An already-hidden cursor is disabled on
all active pipes without waiting, because its surface is not being retired. Modesets retire the cursor before display or framebuffer changes and restore
the requested visibility and position after the new pipe is active. DPMS
transitions retire before power-down and restore after the pipes return to
DPMS-on. Accelerant teardown also requests retirement before destroying the
shared locks. If the kernel cursor allocation is unavailable,
the modeset path still explicitly disables the Haswell cursor plane.

The pure helper test covers A/B/C register and live-surface selection,
independent hotspot coordinates and sign bits, clipping/off-screen behavior,
legacy mask conversion, full-color RGBA channel conversion, suballocation
alignment, guard-PTE allocation size, and the 32-bit graphics-address limit.
The test is registered in the accelerant test Jamfile. Neither the Haiku
accelerant test nor a full Haiku build has been run in this environment, and
physical Intel HD Graphics 4600 validation is still required. In particular,
the cursor format/position sequence, actual GTT scanout, cursor update latency,
vblank interrupt attribution, multi-display behavior, and invert-mask
compatibility must be checked on Haswell hardware before calling this
production-ready.


Primary register reference: Intel Haswell PRM, Volume 2c, CUR_CTL (pp. 704-707),
CUR_BASE (pp. 708-709), and CUR_POS (pp. 710-711):
https://cdrdv2-public.intel.com/690873/intel-gfx-prm-osrc-hsw-commandreference-registers_0.pdf
### BCS ring safety follow-up

The queue wrapper now records whether it actually acquired the ring benaphore. A failed acquisition leaves the queue inert and the destructor does not publish a tail or release a lock it does not own. Queue construction also rejects a disabled or malformed ring before touching its lock.

Ring-space accounting now preserves an eight-byte guard gap at initialization and after reading HEAD. This avoids the ambiguous full-versus-empty condition in which software could advance TAIL onto HEAD after consuming every byte in the ring. Invalid ring setup explicitly disables the hardware ring when its MMIO register base is available.

These are software-side safety corrections; they do not establish that the BCS command packets have executed correctly on a Haswell device.

### BCS completion fence and shared-page lifetime

Haswell BCS completion uses a dedicated GGTT-visible scratch page allocated by the kernel driver. Each release/get-sync-token operation appends two three-DWORD MI_FLUSH_DW packets. Both use Post-Sync Operation = Write Immediate Data and DWord Length = 1. DW1 carries GraphicsAddress[31:3] and the GGTT destination-address selector in bit 2; DW2 carries the immediate DWord. The first packet writes the low 32 bits of the monotonic sequence to scratch offset +0; the second writes the high 32 bits to offset +8. Both destination addresses are QWord-aligned; the allocator also keeps address bit 5 clear as a conservative restriction (the PRM specifically requires this for QWord writes). QueueCommands appends a NOOP after each three-DWORD packet to preserve eight-byte ring alignment, and a compile-time assertion checks the packet size.

The low DWORD is written first and the high DWORD second. Each MI_FLUSH_DW pauses the BCS parser until pending drawing work has completed, so the low-DWORD write alone is a valid completion marker while the high half is unchanged. At a low-DWORD rollover, the wrapped low value cannot satisfy the new 64-bit token; the later high-DWORD write advances the epoch. High/low/high polling detects a high-half change during sampling and retries, while an old high half paired with a newer low half remains below the new epoch. This avoids requiring an atomic 64-bit CPU load or assuming an atomic 64-bit device store on 32-bit Haiku.

The sequence is allocated while holding the BCS ring lock and published with the command tail. This lock ordering prevents a token reader from observing a sequence before both fence packets are visible to the command streamer. sync_to_token() validates the engine ID and that the requested sequence has actually been submitted, then polls the two scratch DWORDs until the requested sequence or a later sequence is visible, or the one-second timeout expires.

The packet format is based on the Haswell Volume 2b command-reference entry for MI_FLUSH_DW (BlitterCS source, DWord/QWord length, DW1 destination-address selector, and immediate data), not on a later-generation PRM. The Haswell PRM states that the parser pauses until pending drawing operations have completed and that a completed post-sync store provides CPU-visible graphics-memory coherence when the relevant cache flush is not inhibited.

The scratch page is allocated from the same GART aperture as the BCS ring, recorded in shared_info by aperture-relative offset, and zero-initialized before the accelerant can submit work. A locked atomic memory barrier drains the CPU write-combining buffer before the GPU can reuse the page. It is not freed by an individual accelerant clone: it remains pinned for the entire aperture lifetime so every clone sees the same completion record. Primary accelerant teardown serializes against engine users, submits and waits for a final fence, and then disables the BCS ring. Kernel driver teardown disables the BCS ring again before unmapping the aperture, which releases the ring and scratch allocation together. If scratch allocation or address validation fails during initialization, the BCS ring allocation is released and the engine is not exposed.

A completion timeout or failure to queue the fence marks the BCS ring failed and prevents subsequent QueueCommands owners from publishing work. This is fail-stop containment, not a hardware reset/recovery sequence. Physical-device validation is still required to confirm command acceptance, GGTT addressing, CPU visibility, and timeout behavior.

intel_fill_span() now encodes each Haiku inclusive one-row span as a validated one-row XY_COLOR_BLT. This avoids the additional mono-pattern setup and XY_SCANLINES_BLT payload rules. The B_FILL_SPAN hook is now exposed. Runtime endpoint semantics, color correctness, and rendering still require Haiku and physical-device validation.

Haswell Volume 2b, MI_FLUSH_DW command reference (BlitterCS, pp. 266-268):
https://cdrdv2-public.intel.com/690808/intel-gfx-prm-osrc-hsw-commandreference-instructions_0.pdf

The remaining release gates are: span BLT endpoint/color verification; a real BCS reset/recovery path after fail-stop; run the BCS fence and BLT validation test targets; a successful Haiku build; and physical HD Graphics 4600 tests covering fill, invert, overlap-safe copies, MI_FLUSH_DW token retirement, CPU/GPU visibility, repeated wraparound, timeout containment, and engine teardown.
