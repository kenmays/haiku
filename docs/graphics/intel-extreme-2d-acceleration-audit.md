# Intel Extreme 2D acceleration generation audit

Status: source-code audit of `work/haswell-0412-2d-foundation`. This records command submission paths visible in the branch; it is not a claim of runtime validation on physical hardware.

## Executive summary

The accelerant contains a legacy XY BLT command path. It submits `XY_COMMAND_SOURCE_BLIT` and `XY_COMMAND_COLOR_BLIT` packets to the ring returned by `get_2d_ring_buffer()`. The kernel allocates and exposes `INTEL_PRIMARY_RING_BUFFER` at MMIO offset `0x02030`; the separate blitter ring base is `INTEL_BLITTER_RING_BUFFER` at `0x22030`.

The original generic selector returned the primary/render ring for every non-Haswell generation. That was not a valid substitute for the dedicated BCS command streamer introduced with Gen6. The audit added a safety guard: Gen6+ no longer exposes that ring to the legacy 2D hooks. Haswell retains its CPU fallback and does not submit BCS commands. The branch still has no complete BCS ring, submission, and completion-fence implementation.

## Generation inventory

| Generation / family | Branch behavior | Assessment |
|---|---|---|
| Gen2 (i830/i845/i855/i865 groups) | Legacy XY BLT packets are submitted through the primary ring when the ring allocation/setup succeeds. | Legacy render-ring BLT path present; not hardware-tested in this audit. |
| Gen3 (915/945/G33/Pineview groups) | Same legacy XY BLT packet path and primary ring. | Legacy render-ring BLT path present; per-chipset command/format coverage not certified. |
| Gen4 (965/G4x groups) | Same legacy XY BLT packet path and primary ring. | Legacy render-ring BLT path present; per-chipset command/format coverage not certified. |
| Gen5 (Ironlake) | Same legacy XY BLT packet path and primary ring. | Legacy render-ring BLT path present; per-chipset command/format coverage not certified. |
| Gen6 (Sandy Bridge) | Before the safety correction, generic code attempted to send legacy XY BLT packets to the primary/render ring. The driver does not initialize a BCS ring for 2D work; the updated selector now disables this path. | No valid BCS acceleration path. Do not count the render-ring submission as working BLT acceleration. |
| Gen7 (Ivy Bridge / ValleyView) | Previously selected the generic primary ring; the updated selector disables this path. No generation-specific BCS setup or BCS fence. | No verified BCS acceleration path. |
| Gen7.5 (Haswell) | Explicit CPU raster fallback; `get_2d_ring_buffer()` returns NULL; sync token counter is zero and no BCS fence is emitted. | CPU rendering only; no 2D hardware acceleration. |
| Gen8 (Broadwell / CherryView) | Generic path is now disabled by the Gen6+ selector guard; no corresponding BCS lifecycle exists in this accelerant. | No verified 2D hardware acceleration. |
| Gen9 (Skylake through Jasper Lake profiles) | Generic path previously selected the primary/render ring; no corresponding BCS lifecycle in this accelerant. | No verified 2D hardware acceleration. |
| Gen10 (Cannon Lake) | No complete BCS path; profile support is incomplete. | No verified 2D hardware acceleration. |
| Gen11 (Ice Lake) | No complete BCS path; profile support is incomplete. | No verified 2D hardware acceleration. |
| Gen12 and later | PCI catalogue entries may identify devices, but the kernel's validated legacy chipset-profile table does not enable a supported initialization path for these platforms. | No initialized 2D path; PCI-ID recognition is not driver support. |

## Source evidence

- `src/add-ons/accelerants/intel_extreme/engine.cpp`
  - `get_2d_ring_buffer()` selected `primary_ring_buffer` for all non-Haswell devices.
  - `intel_screen_to_screen_blit()` emits `xy_source_blit_command`.
  - `intel_fill_rectangle()`, `intel_invert_rectangle()`, and `intel_fill_span()` emit color BLT packets.
  - Haswell explicitly uses `cpu_blit()` / `cpu_fill()`; its sync token counter is zero.
- `headers/private/graphics/intel_extreme/intel_extreme.h`
  - `INTEL_PRIMARY_RING_BUFFER = 0x02030`.
  - `INTEL_BLITTER_RING_BUFFER = 0x22030`.
  - Legacy XY BLT opcodes are defined in the command constants.
  - `DeviceType::Generation()` maps the legacy families through Gen11/Gen12 classifications.
- `src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp`
  - Allocates the primary ring and assigns its register base to `INTEL_PRIMARY_RING_BUFFER`.
  - Haswell stale-BCS handling only contains/stops a previously enabled BCS ring; it is not an active BCS submission path.
- `docs/graphics/haswell-bcs-prm-audit.md`
  - Documents the missing Haswell BCS ring setup, HWSP completion, cache-coherency protocol, and buffer retirement.

## Important qualification: desktop usage

The presence of accelerant engine hooks does not mean the Haiku app_server uses them for normal desktop drawing. Haiku removed its legacy app_server 2D hardware-acceleration integration because it was disabled and had drawbacks on modern systems. The accelerant hooks remain callable by other clients, but their presence alone is not proof of end-to-end desktop acceleration.

## Safety correction

The generic ring selector previously routed Gen6+ BLT commands to the primary/render ring. This audit corrects that: Gen6+ now reports no legacy 2D hardware engine until a separately initialized and synchronized BCS implementation exists. Haswell remains the exception only in that it exposes its synchronous CPU-raster engine, not GPU acceleration.

## Validation still required

1. Confirm each Gen2–Gen5 chipset's exact BLT command support, pitch/alignment, format, tiling, and ring semantics against its own Intel PRM.
2. Build and run the accelerant and the relevant unit tests.
3. Exercise copy/fill/invert on representative Gen2, Gen3, Gen4, and Gen5 hardware or a sufficiently faithful emulator.
4. Implement BCS separately for Gen6+ with kernel-owned ring/HWSP, actual completion fences, cache-coherency, fault handling, and buffer lifetime management.
5. Revisit app_server integration separately; driver hook availability is not equivalent to active desktop use.

No build, emulator, or physical-hardware validation is claimed by this audit.
