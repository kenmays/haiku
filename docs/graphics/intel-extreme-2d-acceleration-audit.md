# Intel Extreme 2D rendering policy and generation audit

## Gen2 (Intel 830/845-class) status — fail closed

Gen2 CPU framebuffer drawing remains deliberately unavailable. The shared CPU raster hooks must not infer that a CPU mapping is linear merely because the framebuffer pointer, pitch, and graphics-memory bounds are internally consistent.

The Intel 810 Chipset Family Programmer's Reference Manual (Order Number 298026-001, November 1999) documents eight read/write graphics-memory fence registers, FENCE[0:7], at MMIO offsets 0x02000–0x0201f. The same manual states that these registers implement memory tiling. This establishes the register block and its purpose for the 810 family; it does not establish that every 830/845 variant has identical fence semantics, nor that writing zero is a safe disable sequence while display scanout is active.

Consequently, the current `Generation() < 6` rejection in `cpu_framebuffer_is_valid()` is the correct fail-closed behavior for Gen2 through Gen5. Do not remove it, and do not reuse Gen6+ fence handling. Before Gen2 can be enabled, obtain the exact 830/845 chipset PRMs and errata, verify the device-specific MMIO mapping and FENCE field definitions/access widths, establish a safe quiesce/disable/readback sequence, and prove that the active scanout surface is linear and remains so across modesets and teardown. If any of those conditions cannot be proven, keep the CPU drawing engine count at zero.

The 810 PRM also describes the graphics address translation table and graphics-memory aperture separately from the register block. A framebuffer pointer in the aperture is therefore not, by itself, proof of a physically linear CPU surface. Gen2 display initialization, stolen-memory sizing, GTT setup, output routing, and mode programming remain separate enablement gates; this audit entry does not claim those paths are complete.

Validation status: source reviewed; no Gen2 hardware, emulator, or build/test validation performed. CPU-only 2D policy remains unchanged: no GPU BLT/BCS submission is enabled.


Status: implementation policy and source audit for `work/haswell-0412-2d-foundation`.

## Required policy

The Intel Extreme accelerant uses **CPU-only software rendering for every Intel GPU generation**. The 2D engine hooks must not submit drawing or blitting commands to any Intel GPU engine:

- No legacy XY BLT packets on the render/primary ring.
- No BCS/Blitter Command Streamer submissions, including Gen6 and later.
- No GPU 2D completion fence, HWSP sequence, or asynchronous 2D queue.
- Engine synchronization is synchronous CPU completion. The accelerant drains write-combining framebuffer stores with an `sfence` before publishing completion.
- If the active framebuffer cannot be validated for the CPU raster implementation, the accelerant must not advertise/acquire the 2D engine. It must not silently fall back to GPU BLTs.

This is a deliberate driver policy, not a claim that Intel hardware lacks BLT engines. GPU display functions (scanout, modesetting, cursor planes, overlays, and display synchronization) are separate from the 2D drawing policy and are not disabled by this document.

## Authority and source hierarchy

Intel's official Programmer's Reference Manuals (PRMs), hardware specifications, and Intel-published programming documentation are the authority for hardware behavior: register definitions, command formats, memory layout, synchronization, display-plane capabilities, and generation-specific restrictions.

- Intel PRM overview: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html
- Intel PRM index / hardware specifications: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/hardware-specs.html
- Intel's official Haswell PRM listing, including Volume 5: Memory Views: https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/intel-core-processor-2013.html
- Haswell Volume 5: Memory Views (official Intel-hosted PDF): https://cdrdv2-public.intel.com/690966/intel-gfx-prm-osrc-hsw-memory-views.pdf
- Intel confirms that PRMs describe architectural behavior and the programming environment, including register, instruction, memory interfaces, and device behavior: https://www.intel.com/content/www/us/en/support/articles/000101642/graphics.html

Haiku source code is authoritative only for what this driver currently implements. Linux i915, Mesa, other operating systems, third-party register headers, and inferred PCI-ID families may be useful cross-checks, but they do not override the applicable Intel PRM. Every hardware claim must be checked against the exact platform/generation PRM and errata; do not copy register layouts or workarounds between generations without confirmation.

## Generation policy

| Intel graphics generation | 2D drawing behavior in this branch |
|---|---|
| Gen2 | CPU-only policy; software engine not advertised until legacy fence state is validated |
| Gen3 | CPU-only policy; software engine not advertised until legacy fence state is validated |
| Gen4 | CPU-only policy; software engine not advertised until legacy fence state is validated |
| Gen5 | CPU-only policy; software engine not advertised until legacy fence state is validated |
| Gen6 | CPU software rendering only; do not submit to BCS |
| Gen7 / Gen7.5 (including Haswell HD 4600) | CPU software rendering only; no BCS or render-ring BLTs |
| Gen8 | CPU software rendering only |
| Gen9 / Gen9.5 | CPU software rendering only |
| Gen10 | CPU software rendering only |
| Gen11 | CPU software rendering only |
| Gen12 and later, including Xe families | CPU software rendering only, when the platform is otherwise initialized and a safely addressable framebuffer is available |

PCI-ID recognition does not imply complete chipset initialization or display support. A generation may be identified in the device catalogue while remaining unsupported for initialization or particular display features. CPU 2D engine availability is separately gated by framebuffer validation.

## Implementation in this branch

`src/add-ons/accelerants/intel_extreme/engine.cpp` now implements the 2D accelerant hooks through the synchronous CPU raster routines:

- `intel_screen_to_screen_blit()` calls the CPU copy routine.
- `intel_fill_rectangle()` and `intel_fill_span()` call the CPU fill routine.
- `intel_invert_rectangle()` performs CPU-side inversion.
- `intel_accelerant_engine_count()` advertises one engine only when the active framebuffer passes validation.
- `intel_acquire_engine()` rejects invalid/unaddressable framebuffer surfaces.
- `intel_release_engine()`, `intel_wait_engine_idle_status()`, and sync-token functions represent synchronous CPU completion; there is no GPU queue or BCS fence.

The primary ring may still exist for non-2D command users such as legacy display/overlay operations. Its existence is not permission to submit 2D BLT packets. The dedicated BCS register block and BLT engine described by Intel PRMs are intentionally unused by the 2D hooks.

The CPU raster helpers accept validated 8-, 16-, and 32-bit linear surfaces and use CPU-specific pitch validation rather than inheriting GPU BLT pitch restrictions. They do not implement tiled or otherwise non-linear mappings.

Intel's Haswell Memory Views PRM states that processor accesses through the Graphics Memory Aperture detect tiled regions through fence registers. The accelerant clears the Gen6+ fence registers during initialization, but does not yet inspect or clear the legacy Gen2-Gen5 fence state. Therefore `cpu_framebuffer_is_valid()` deliberately fails closed for Gen2-Gen5 and does not advertise the software engine on those generations until the applicable legacy fence registers and reset/firmware state are audited against their own Intel PRMs. This is a temporary availability restriction, not permission to use GPU BLTs. Gen6+ still requires runtime framebuffer bounds and linear-surface validation.

## Intel hardware capability is not driver policy

Intel PRMs document BLT engines on relevant generations. For example, Intel's Skylake PRM describes the separate Blitter Command Streamer introduced with Sandy Bridge and its separate register block. Intel's Copy Engine PRM describes the classical BLT engine and its copy/fill capabilities:

- Intel Skylake PRM, Volume 11: Blitter: https://www.x.org/docs/intel/SKL/rev01/intel-gfx-prm-osrc-skl-vol11-blitter.pdf
- Intel Tiger Lake PRM, Volume 10: Copy Engine: https://cdrdv2-public.intel.com/705824/intel-gfx-prm-osrc-tgl-vol-10-copy-engine.pdf

These documents establish hardware capability and programming requirements, not that this Haiku accelerant uses those engines. The chosen policy is to leave all such GPU 2D engines unused.

## Validation status and remaining work

- Source changes have been committed, but no build or unit-test run is claimed.
- No emulator or physical Intel hardware validation is claimed.
- `HaswellCpuRasterTest` now covers overlap directions, 8/16/32-bit fill/invert, padded rows, byte-granular software pitches, and framebuffer bounds. The test source has not been built or run in this session.
- Confirm linear CPU framebuffer mapping per generation and per display mode before advertising the 2D engine. Gen2-Gen5 are currently gated off because their legacy fence state is not validated. Gen6+ fence cleanup also remains an audit item: current code writes only the low dword, and the exact PRM-defined validity/access semantics plus MMIO readback have not yet been verified.
- Framebuffer modesets now take `engine_lock` on every generation, not only Haswell, so a CPU raster callback cannot race replacement/free of the framebuffer. Engine acquisition validates the framebuffer only after taking that lock, closing the validation-to-lock race. `intel_move_display()` also takes the same lock while changing viewport state.
- Audit all call sites and public accelerant hooks to ensure no other path submits GPU drawing commands or exposes an asynchronous GPU 2D token.
- Keep display-engine work (cursor, overlay, plane routing, backlight, EDID/DDC, modesetting) separately validated against each applicable Intel PRM and errata.


## Screen-tearing audit

### Confirmed architectural risk

The app_server's normal drawing path is already double-buffered in system memory: `AccelerantHWInterface::SetMode()` allocates a `MallocBuffer` as `fBackBuffer`; `HWInterface::DrawingBuffer()` selects it when `IsDoubleBuffered()` is true; and `HWInterface::Invalidate()` calls `CopyBackToFront()` to copy dirty regions into the accelerant's `fFrontBuffer`. The accelerant front buffer is the scanout allocation returned by `intel_get_frame_buffer_config()`. This avoids rendering each primitive directly into scanout memory, but the dirty-region copy still writes the active front buffer while the display engine scans it. A copy can overlap active scanout, so this path can still tear. `engine_lock` in the Intel accelerant does not serialize app_server's generic `_CopyToFront()` writes, and a vblank wait before starting a copy is not a guarantee that the entire copy finishes during blanking.

The current accelerant exposes one framebuffer allocation and does not implement a primary-plane page-flip queue or a second scanout surface. Therefore the CPU-only rendering policy cannot promise tear-free full-frame updates on this architecture. A real fix requires a supported presentation path: render into a non-scanned back buffer, issue a generation-correct synchronous plane surface update at the display engine's defined double-buffer update point, wait for confirmed flip completion, then retire/reuse the old front buffer only after scanout has stopped referencing it. If the Haiku accelerant API cannot express that lifecycle, the driver must document the limitation rather than pretend that waiting for vblank around individual drawing hooks solves it.

### Source paths reviewed

- `intel_get_frame_buffer_config()` returns the current scanout framebuffer and pitch, wrapped by app_server's `AccelerantBuffer` as `fFrontBuffer`.
- The app_server separately allocates a CPU-memory `MallocBuffer` as `fBackBuffer`; normal drawing targets this buffer, not the Intel accelerant's drawing hooks.
- `HWInterface::Invalidate()` copies dirty rectangles from the system-memory back buffer to the active scanout front buffer through `_CopyBackToFront()` / `_CopyToFront()`. That copy is the remaining tearing window.
- The Intel accelerant's CPU blit/fill/invert hooks are not the app_server's normal back-to-front presentation path; the current app_server source no longer wires up the legacy 2D acceleration hooks.
- `intel_move_display()` previously changed the viewport and programmed plane base/offset registers without taking `engine_lock`. It now serializes the viewport metadata/register update against CPU raster callbacks. This prevents a raster operation from racing a pan-state transition; it does not make in-place rendering tear-free.
- `set_frame_buffer_registers()` writes the Haswell plane offset before the surface register, with a posting read after each write. The surface write is the final arm/update write in this path. Exact register update semantics must be validated against the Haswell Display Engine PRM before treating this as a complete atomic flip implementation.
- `wait_for_vblank()` consumes a shared vblank semaphore and has a bounded timeout. A successful semaphore acquire alone is not a proof that a particular plane surface update has latched. Haswell cursor and sprite paths use pipe-qualified vblank notifications and live-surface readback for retirement; primary-plane page flipping needs equivalent generation-appropriate completion tracking.
- The kernel interrupt handler releases the global and pipe-qualified semaphores only when a thread is already waiting (it checks the semaphore's waiter count). Thus these are wakeups for the next observed vblank, not queued frame counters or flip-completion events. The Haswell pipe semaphore identifies the pipe, but still does not identify a specific primary-plane surface update. A future flip implementation must arm/sequence its wait around the update and use the Haswell PRM-defined completion or live-surface evidence.
- `Pipe::Enable()` waits for vblank around primary-plane enable/disable, but this does not synchronize normal CPU writes to the active framebuffer.

### Corrected app_server buffering model

The earlier single-buffer description was incomplete. Haiku's app_server keeps a separate CPU-memory drawing buffer, but it does not make that buffer a scanout surface:

- `AccelerantHWInterface::SetMode()` allocates `MallocBuffer` for `fBackBuffer`.
- `HWInterface::DrawingBuffer()` returns `BackBuffer()` when double buffering is enabled.
- `HWInterface::Invalidate()` calls `CopyBackToFront()`, which walks dirty rectangles and copies them into the scanout `FrontBuffer()` using CPU writes.
- The Intel accelerant's `engine_lock` does not cover this generic app_server copy path.

Therefore the exact remaining tearing mechanism is **dirty-region back-to-front memcpy into the active scanout buffer**, not ordinary drawing primitives being rasterized into the scanout buffer. The system-memory back buffer improves drawing isolation, but it is not an atomic presentation buffer. A vblank wait cannot guarantee a variable-size region copy completes before scanout resumes.

This also changes the scope of a real fix: it must be designed at the app_server presentation layer as well as the accelerant. A proper page-flip path would need the app_server to render into an independently allocated scanout-capable back surface, ask the accelerant to queue a synchronous primary-plane update, wait for the matching flip completion, and retain the old surface until it is no longer scanned out. The existing `MallocBuffer` is ordinary CPU memory and cannot simply be passed to the plane as a hardware surface. Do not replace the dirty copy with a flip until memory allocation, mapping, format/stride validation, synchronization, and lifetime contracts exist.

### Haiku accelerant presentation-interface audit

The current app_server/accelerant presentation contract does not provide the lifecycle needed for a safe primary-plane page flip:

- The hook table exposes `B_GET_FRAME_BUFFER_CONFIG`, `B_MOVE_DISPLAY`, and `B_ACCELERANT_RETRACE_SEMAPHORE`; it does not expose a buffer-swap, page-flip submission, flip-completion, or buffer-retirement hook.
- `intel_get_frame_buffer_config()` returns one current framebuffer pointer, one DMA address, and one pitch. It does not publish a separately owned render/back buffer.
- `intel_move_display()` changes the viewport within that same virtual framebuffer. It is panning, not a swap between independently allocated scanout surfaces.
- `intel_accelerant_retrace_semaphore()` returns the shared retrace semaphore. A retrace notification is not tied to a submitted surface update and cannot by itself identify which buffer is live.
- `set_frame_buffer_base()` programs the same framebuffer address for both legacy display offsets; the source already notes that separate framebuffer addresses are not implemented.

Consequently, adding an internal second allocation and writing the surface register from an ad hoc driver path would not complete the public lifecycle: the app_server and accelerant clients would still receive only the single front-buffer mapping, and there would be no API contract for choosing a back buffer, submitting a flip, waiting for that flip, or releasing the previous buffer. Do not silently change the pointer returned by `B_GET_FRAME_BUFFER_CONFIG` between calls; clients may retain and write the previously returned mapping.

**Decision:** no page-flip code is added under the existing hook contract. A proper tear-free implementation requires either a Haiku accelerant API extension (with explicit buffer allocation/acquire, submit, completion, and release semantics) and corresponding app_server/client integration, or a different documented rendering contract. Until then, direct CPU rendering remains single-front-buffer and may tear.

### Intel display synchronization requirements

Intel PRM material describes synchronous plane updates as taking effect at the display engine's defined frame/vblank update point. Asynchronous surface updates can occur mid-frame and may tear. For Haswell, use the official 2013 Haswell Display Engine / Display Registers PRM volumes and applicable errata for the exact register fields, arming sequence, pipe interrupt status, and live-surface semantics. Do not transplant newer Tiger Lake register names or semantics into Haswell code.

### Required follow-up before claiming tear-free output

1. Implement or prove an API-supported back-buffer/page-flip lifecycle for the primary plane.
2. Use synchronous (not asynchronous) surface updates and arm them using the exact Haswell PRM sequence.
3. Track the matching pipe's flip/vblank completion, distinguish stale semaphore notifications, and verify the live surface where the PRM provides a live register.
4. Keep both old and new surfaces allocated until the old surface is no longer live; do not infer completion merely from the MMIO posting read.
5. Audit every path that changes plane base, stride, format, offset, enable state, or pipe routing for atomic update ordering.
6. Test under continuous high-rate full-screen redraw, panning, mode changes, DPMS transitions, and multiple refresh rates. A successful build is not evidence that tearing is absent.

**Current conclusion:** the panning-vs-raster race is now serialized, but the active-front-buffer CPU drawing design remains capable of tearing. No tear-free claim is made.


### Buffer ownership and mode-change lifecycle audit

The app_server buffer classes have materially different ownership semantics:

- `AccelerantHWInterface` owns the `fFrontBuffer` and `fBackBuffer` wrapper objects through `ObjectDeleter`. The front wrapper is an `AccelerantBuffer`; the back wrapper is a `MallocBuffer`.
- `AccelerantBuffer` copies `display_mode` and `frame_buffer_config` metadata. Its `Bits()` method returns the raw `frame_buffer_config.frame_buffer` pointer (plus an optional virtual-height offset for the legacy offscreen mode). Its destructor does not unmap, free, or otherwise retire the framebuffer allocation. The allocation and mapping remain owned by the accelerant/kernel side.
- `MallocBuffer` allocates ordinary process memory with `malloc(width * 4 * height)` and frees it in its destructor. It has no scanout allocation, DMA address, pinning, mapping, or hardware-lifetime contract.
- `HWInterface::DrawingBuffer()` returns the back wrapper when present and otherwise returns the front wrapper. Therefore losing the back buffer is not a harmless disabled-double-buffer state: drawing silently targets the active scanout buffer.

#### Confirmed mode-change failure windows

`AccelerantHWInterface::SetMode()` currently performs the following operations under the app_server's exclusive `HWInterface` lock:

1. Calls the accelerant's `B_SET_DISPLAY_MODE` hook (or selects a fallback mode).
2. Immediately publishes the selected mode to `fDisplayMode` and `fFrontBuffer`.
3. Retrieves and stores the new framebuffer configuration in `fFrontBuffer`.
4. Calls `_UpdateHooksAfterModeChange()`.
5. If the old back buffer is absent or its dimensions differ (and in the B_RGB32 special case), destroys it with `fBackBuffer.Unset()`.
6. Allocates a replacement `MallocBuffer`; on allocation/init failure, leaves `fBackBuffer` unset and returns the error.
7. Only after those steps updates the palette and notifies framebuffer listeners.

This is not a transactional modeset. In particular:

- If `_UpdateFrameBufferConfig()` fails after the hardware accepted the new mode, `fDisplayMode` and the front wrapper's mode metadata have already changed, while the old framebuffer configuration may still be retained. The method returns before listener notification or rollback.
- If replacement `MallocBuffer` allocation or initialization fails, the hardware mode and front-buffer configuration have already changed, the old back buffer has already been destroyed, and `fBackBuffer` remains null. Because `DrawingBuffer()` then selects `FrontBuffer()`, a later drawing caller that proceeds despite the failed mode transition can write directly to scanout.
- The listener notification is delayed until after allocation succeeds. Components may therefore retain assumptions about the prior framebuffer after the hardware has already switched.
- The current code's TODO explicitly acknowledges that mode changes can fail after state mutation and may need rollback.

These are app_server lifecycle defects relevant to any future presentation extension. They are not fixed by adding a driver-side second surface or by serializing the Intel CPU raster engine.

#### Shutdown and object lifetime boundary

`AccelerantHWInterface::Shutdown()` calls the accelerant's uninitialization hook, unloads the accelerant image, and closes the graphics-device file descriptor. It does not explicitly clear `fBackBuffer` or `fFrontBuffer`. The wrapper objects are later destroyed by their `ObjectDeleter` members, but `AccelerantBuffer` does not own or retire the underlying framebuffer mapping. This is only safe if the app_server has already stopped all drawing and no caller can use the raw `Bits()` pointer after shutdown begins. The current class does not itself encode that quiescence in the buffer type or a per-buffer reference.

A future scanout-buffer API must make this boundary explicit: stop new submissions, wait for any CPU writers and outstanding display references, disable or replace scanout as required by the PRM, confirm the old surface is no longer live, then release the mapping/allocation. Unloading the accelerant or destroying a C++ wrapper is not proof that the display engine has stopped reading a surface.

#### Required transactional redesign

Before implementing a page flip, mode changes need a prepare/commit/rollback structure:

1. Validate the requested mode and prepare all app_server-side resources that can be allocated before destroying the current back buffer.
2. Ask the accelerant to set the mode and retrieve the resulting framebuffer configuration into temporary state; validate pointer, pitch, dimensions, color space, and mapping bounds before publishing it.
3. Allocate and initialize the replacement CPU drawing buffer (or scanout-capable presentation surface, if the API extension exists) before replacing the currently usable buffer objects wherever the driver contract permits.
4. Commit the new mode and buffer objects together while exclusive access is held, then notify listeners exactly once with the committed state.
5. If any step after hardware modesetting fails and rollback is possible, restore the prior hardware mode/configuration and preserve the old buffer objects. If rollback is not possible, transition the interface to an explicit unavailable/error state; never leave a null back buffer that makes `DrawingBuffer()` silently select scanout as an accidental fallback.
6. During shutdown, quiesce drawing and presentation users before uninitializing the accelerant. Make buffer invalidation observable so no caller can keep using a stale framebuffer pointer.

The accelerant API extension must define who allocates and maps each scanout surface, who owns it, how app_server CPU rendering obtains a writable view, how submit/completion identifies a particular flip, and when the previous surface may be released. A raw pointer swap in `frame_buffer_config` is insufficient because existing callers can retain the old pointer.

**Decision:** this pass records the concrete lifecycle hazards and the minimum transactional contract; it does not add an incomplete flip hook or change current rendering behavior. Until the app_server and accelerant implement the complete ownership and retirement protocol, retain the existing CPU-memory drawing buffer plus copy-to-front fallback, and do not claim tear-free output.


### Follow-up: checked CPU back-buffer allocation

`src/servers/app/drawing/MallocBuffer.cpp` now checks the full allocation size before multiplying width, four bytes per pixel, and height. The previous expression performed its multiplication in 32-bit unsigned arithmetic and could wrap for sufficiently large dimensions, returning a smaller allocation while the buffer continued to report the requested width, height, and pitch. The constructor now rejects dimensions whose complete byte count cannot be represented by `size_t`.

This closes an allocation-size overflow in the CPU drawing buffer, but it does not make `SetMode()` transactional. The outstanding mode-change work remains:

- Prepare a replacement back buffer without destroying the current one.
- Stage the new mode and framebuffer configuration separately from the published state.
- Commit the new mode, front-buffer metadata, and replacement back buffer together.
- On failure after a hardware mode switch, restore the prior hardware mode and framebuffer configuration where possible. If restoration cannot be proven, fail the display interface closed rather than allowing drawing against a mismatched or stale buffer.
- Preserve the existing buffer until all users are excluded by the app_server's write lock and the new state is ready.

Do not treat preserving the old buffer pointer alone as sufficient: after a successful hardware mode switch its dimensions may no longer match the active display mode. A transactional change must either roll back the hardware mode or prevent all drawing and copying until a consistent state has been restored.


### Transactional app_server modeset preparation (incremental implementation)

`AccelerantHWInterface::SetMode()` now stages the new framebuffer configuration in a local value and prepares a replacement CPU `MallocBuffer` before publishing the new mode or destroying the previous back buffer. The exclusive `HWInterface` write lock remains held across the transition. The old back buffer is replaced only after the new mode, framebuffer configuration, and required CPU buffer are ready.

Failure handling now follows these rules:

- If a non-initial accelerant modeset is rejected, the app_server attempts to restore the previous mode and re-queries its framebuffer configuration.
- If the new mode is accepted but framebuffer configuration retrieval/validation or replacement back-buffer allocation fails, the app_server attempts the same restoration.
- The restored mode is considered usable only when its retained back buffer still matches the restored virtual dimensions and the framebuffer configuration has a non-null mapping and a pitch large enough for the restored mode's virtual width and pixel format.
- If restoration cannot be proven, `fModeValid` remains false. `BackBuffer()` returns null and `IsDoubleBuffered()` remains true, so the base `HWInterface::DrawingBuffer()` path cannot silently fall back to the active scanout buffer.
- The mode, framebuffer wrapper, back buffer, hook refresh, palette, and listener notification are published only on the successful path.

The change is intentionally incremental. The accelerant API does not provide an atomic hardware modeset transaction, so rollback is best-effort. If both the requested transition and restoration fail, the app_server blocks the normal drawing-buffer path but cannot guarantee that every independent display consumer has stopped using previously observed display metadata. This is not a substitute for a broader invalidation/quiescence protocol.

No page-flip, vblank-copy, or GPU 2D path was added. The CPU-memory back buffer and existing copy-to-front behavior remain in place. The upstream Haiku change record specifically identifies legacy accelerant 2D acceleration as breaking double buffering and reintroducing flicker, reinforcing that a driver-side blit is not an acceptable substitute for a complete presentation lifecycle. [Haiku change record](https://marc.info/?l=haiku-commits&m=173295652130337&q=p3)

**Validation status:** source changes reviewed for state ordering and failure-path intent, but no Haiku build, unit test, runtime modeset, failure injection, or physical Intel hardware validation has been run. Treat this as unvalidated implementation work, not proof of tear-free presentation.


### Modeset recovery policy tests (added, not yet executed)

A small pure policy header, `src/servers/app/drawing/ModeTransitionPolicy.h`, now centralizes the decisions used by `AccelerantHWInterface` for:

- retaining a prior mode only when a previous mode existed and rollback succeeded;
- forcing the drawing path through the back-buffer route while the mode is invalid, rather than falling through to scanout;
- exposing a back buffer only when the mode is valid and the buffer exists;
- requiring retained back-buffer dimensions to match the restored mode; and
- rejecting framebuffer configurations with a null mapping or a pitch smaller than the active mode's minimum row size. The minimum is derived from Haiku's get_pixel_size_for() pixel-chunk, pixels-per-chunk, and row-alignment metadata, with multiplication and alignment overflow rejected.

The app_server unit-test add-on registers `ModeTransitionPolicyTest` with cases for rollback outcomes, fail-closed drawing selection, buffer dimension mismatches, and framebuffer mapping/minimum-pitch validation.

These are policy-level unit tests, not an accelerant-hook integration test. They do not simulate a driver rejecting `B_SET_DISPLAY_MODE`, failing `B_GET_FRAME_BUFFER_CONFIG`, or forcing `MallocBuffer` allocation failure. Such end-to-end failure injection still requires a controllable accelerant test double or a dedicated test seam around the hook calls.

**Validation status update:** the test source is registered in the Jamfile, but neither the test add-on nor the app_server has been built or run in this environment. No CI run was returned for the latest commit. No claim of successful compilation or execution is made.


### Framebuffer pitch validation hardening

The modeset path now validates framebuffer pitch against the active mode rather than accepting any non-zero pitch. It uses Haiku's get_pixel_size_for() API to derive the storage chunk size, pixels per chunk, and row alignment. This handles packed formats such as B_GRAY1, 24-bit formats, and subsampled YUV layouts without incorrectly assuming one integral number of bytes per pixel. The minimum row size is calculated with overflow-safe chunk rounding and alignment. Both the newly selected mode and rollback mode use the same check. Policy tests cover exact-minimum, larger, undersized, packed 1-bit, 24-bit aligned rows, invalid parameters, unmapped buffers, and arithmetic overflow.

This closes a concrete bounds hazard in the app_server's CPU copy-to-front path: a non-null framebuffer mapping with an undersized row pitch must not be treated as a valid scanout surface. It does not replace format-specific validation inside every accelerant, nor does it provide hook-level failure injection. The next test milestone remains a controllable accelerant test double for modeset rejection, framebuffer-query failure, back-buffer allocation failure, rollback failure, and drawing after an invalid transition.

**Validation status:** changes were committed to the working branch, but no Haiku build, unit test execution, CI run, or physical hardware validation has been performed.


### Rollback mode validation

The rollback path now validates the mode returned through the accelerant's in/out `B_SET_DISPLAY_MODE` argument before querying framebuffer configuration or publishing restored state. This matters because a driver may adjust the requested timing or virtual dimensions; rollback is only accepted when the adjusted mode itself passes app_server mode validation, the retained CPU back buffer matches its dimensions, and the returned framebuffer mapping and pitch satisfy the pixel-layout-derived minimum.

This is still best-effort rollback, not an atomic hardware transaction. Hook-level failure injection and a build/test run remain outstanding.

### Pixel-layout-derived framebuffer pitch validation

A follow-up review found that a hand-maintained bytes-per-pixel switch was incomplete: Haiku exposes packed formats and color spaces whose storage cannot be represented by a simple width-times-bytes-per-pixel calculation. The modeset validator now calls get_pixel_size_for() and uses its pixel chunk, pixels-per-chunk, and row-alignment values. This keeps the minimum CPU row-size calculation consistent with Haiku's color-space metadata instead of silently rejecting valid formats or underestimating packed rows.

The helper and unit tests cover packed 1-bit rows, 24-bit rows requiring alignment, and arithmetic overflow. This remains a CPU-side minimum-pitch check only; Intel display-plane stride constraints, surface alignment, tiling, and addressability remain the accelerant's responsibility and must be verified against the relevant Intel PRM for each generation.

**Validation status:** source changes committed; no Haiku build or test execution has been performed.

## Gen2 830/845 register-map and aperture findings

The exact Intel 830M/830MG datasheet is now available for this audit: Intel 830 Chipset Family, 82830 GMCH-M Datasheet, January 2002, Order Number 298338-003. The Intel 845G/845GL/845GV GMCH Datasheet is October 2002, Order Number 290746-002.

### Correct interpretation of legacy FENCE terminology

The earlier Gen2 audit used the Intel 810 PRM's FENCE[0:7] tiling registers as a reason to require legacy fence inspection for every Gen2 chipset. That was too broad. The 830 and 845 documents use the word "Fence" in their AGP transaction tables for an AGP ordering command that inserts a flag into the GMCH request queue. That is not evidence of a CPU graphics-memory tiling-fence register. The accessible 830/845 IGD Device #2 PCI register maps list GMADR and MMADR but do not define the 810-style FENCE[0:7] register block. Do not apply Intel 810 FENCE offsets or reset semantics to 830/845.

This corrects the earlier rationale, not the safety outcome: Gen2 remains disabled because CPU-linear scanout and the actual AGP/GART aperture mapping are not yet proven. The gate must be justified by surface layout and mapping evidence, not by an assumed 810-compatible fence block.

### 830M/830MG hardware facts

- The 830M/830MG IGD uses UMA/DVMT and Intel explicitly describes a tiling architecture in its graphics overview.
- The IGD's GMADR is a PCI memory BAR for the graphics-memory range; the 298338-003 datasheet describes a 64 MB or 128 MB allocation, with base bits [31:27,26].
- The IGD's MMADR is a distinct 512 KB PCI memory BAR for IGD registers and instruction ports, with base bits [31:19]. It is non-prefetchable.
- The 830M/830MG Device #2 register map identifies the IGD PCI device IDs as 3577h for the documented 830M/830MG profile. The driver currently labels 0x3577 "i830GM".
- Device #0 GCC0 bit 9 is Aperture Access Global Enable. Intel says aperture access must not be enabled until the aperture range and translation table have been configured.
- The datasheet explicitly distinguishes the AGP aperture in main memory from graphics memory. Host accesses hitting the graphics aperture are translated through the AGP address translation table.
- Intel documents a native linear mode alongside VGA non-linear mode in its graphics memory configuration description. This makes a linear display surface plausible, but does not prove the current Haiku allocation or active display plane is using that mode.
- The datasheet's "Fence" AGP command is a request-queue ordering marker; it is not a surface tiling-fence register definition.

### 845G/845GL/845GV hardware facts

- The IGD Device #2 PCI ID is 2562h in the 845G/GL/GV datasheet. The driver currently labels 0x2562 "i845G".
- GMADR is a graphics-memory range BAR; MMADR is a separate 512 KB register/instruction-port BAR.
- Device #0 AGPM.APEN bit 1 prevents CPU, hub-interface, and AGP/PCI access to the graphics aperture until its range and translation table have been initialized.
- Device #0 GC.GMS selects the amount of main memory pre-allocated for graphics. Documented choices include 512 KB, 1 MB, and 8 MB. GC.GMEMS controls the GMADR aperture size (64 MB or 128 MB). These are different quantities and must not be conflated.
- Intel's GC description explicitly refers to both VGA (non-linear) and Native (linear) graphics modes.
- The 845G datasheet's AGP "Fence" transaction is also a request-queue ordering mechanism, not a graphics surface tiling-fence register.

### Haiku source findings relevant to Gen2

- `src/add-ons/kernel/drivers/graphics/intel_extreme/driver.cpp` identifies 0x3577 as `INTEL_GROUP_83x` / "i830GM" and 0x2562 as `INTEL_GROUP_83x` / "i845G". The current supported-device table does not distinguish 830M from 830MG or 845G from GL/GV variants when assigning this broad group.
- `src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp` maps the AGP/GART aperture with `gGART->map_aperture()`; the shared `graphics_memory` pointer is set to `aperture_base`, and `graphics_memory_size` comes from `get_aperture_info()`.
- The same file allocates graphics objects through `gGART->allocate_memory()`. Therefore the CPU virtual address used by the renderer is the AGP/GART aperture mapping, not a direct mapping of the GMADR PCI BAR.
- The source enables PCI memory decoding and bus mastering, but the Gen2-specific proof still needs to establish the exact 830/845 GART page-table mapping, page attributes, and whether the selected framebuffer allocation is configured as a linear native scanout surface.
- The current display setup writes the legacy display base registers, but the current audit has not yet verified the 830/845 plane control's tiled/linear format bit, pitch encoding, and active scanout memory layout against the relevant Intel register definitions.

### Updated Gen2 enablement gates

1. Identify the actual GMCH model and stepping from PCI configuration and supported device identity; do not treat 830M/830MG and 845G/GL/GV as one undifferentiated register profile.
2. Verify GMADR, MMADR, AGP aperture, and GART translation as distinct resources. The renderer's CPU pointer must be the mapped aperture VA; the display plane's address must be the correct GMCH-visible graphics address.
3. Verify the AGP aperture global enable and GART initialization order. Never enable aperture access before the translation table is valid.
4. Prove that the framebuffer allocation's GART PTEs map the intended physical pages in linear order, with appropriate CPU caching/write-combining semantics and no aliasing with unrelated allocations.
5. Verify the active primary display plane is in native linear mode, with exact pixel format, pitch, base, and bounds from Intel's 830/845 display register definitions.
6. Keep the CPU 2D engine disabled if the current GART interface cannot expose or validate the mapping attributes needed for those proofs. Do not invent a fence register write to bypass this.
7. Add per-chipset pure tests for BAR sizing/alignment, aperture bounds, GART page continuity, framebuffer pitch/format, and overflow; add register-level tests only after exact definitions are extracted.
8. Keep GPU BLT/BCS submission disabled by project policy. The 830/845 BLT engines are documented hardware capabilities, not permission to use them.

### Status after this source audit

- Corrected the legacy FENCE rationale: do not use the Intel 810 FENCE register block as a surrogate for 830/845.
- Confirmed 830M/830MG and 845G/GL/GV have separate GMADR and MMADR resources and AGP/GART aperture translation.
- Confirmed the Haiku kernel driver currently exposes the GART aperture as `graphics_memory` and allocates surfaces through the GART allocator.
- Not implemented: Gen2-specific GART PTE inspection/linearity validation, plane-format validation, or engine enablement.
- No Gen2 hardware or emulator validation has been performed.

## Gen2 source-document audit — 830M/830MG and 845G/GL/GV

The Gen2 enablement gate remains closed. The available Intel-authored documents improve the chipset inventory, but do not yet authorize a safe legacy-fence reset or prove that the driver's current framebuffer mapping is a linear CPU view on every supported Gen2 device.

### Intel 830M/830MG

The Intel 830 Chipset Family GMCH-M Datasheet, Order Number 298338-003 (January 2002), identifies the 830M/830MG integrated graphics function as PCI device #2 and documents its GMADR graphics-memory aperture and MMADR register range. It separately describes DVMT and pre-allocated graphics memory. The datasheet's register tables list the PCI configuration registers for Device #2, but the accessible text does not provide a Graphics Memory Fence register programming definition, a fence-valid bit definition, or a safe fence-disable sequence.

The same datasheet describes the 830M/830MG 2D engine, BLT engine, display planes, hardware cursor plane, and DDC. Those hardware capabilities do not authorize enabling GPU BLTs under this project's CPU-only 2D policy.

### Intel 845G/845GL/845GV

The Intel 845G/845GL/845GV GMCH Datasheet, Order Number 290746-002 (October 2002), documents the graphics-memory aperture and MMIO register range separately, and describes the GMCH graphics memory as UMA. Intel's 845G/GL DVMT note describes the pre-allocated legacy VGA/SVGA memory separately from dynamically allocated graphics memory. Do not infer that the pre-allocated legacy region is the complete graphics aperture or that every aperture offset is directly backed by contiguous physical memory.

The Intel 845GE/845PE Specification Update, Order Number 251955-003 (June 2003), identifies PCI device ID 8086:2560 for 845GE and records chipset-specific errata/clarifications. It is not a substitute for the 845G/GL/GV specification update and does not establish 845G fence programming semantics.

### What the documents establish, and what they do not

- 830M/830MG and 845G-family graphics memory is not safely described by a single hard-coded framebuffer size; aperture, pre-allocation, and dynamically allocated memory are distinct concepts.
- The 830M/830MG datasheet documents GMADR and MMADR as distinct PCI BAR resources. The driver must use the actual mapped MMIO resource for register access and the actual graphics aperture mapping for framebuffer access; it must not derive one from the other.
- The 845G datasheet documents GMADR and MMADR separately and describes the graphics-memory aperture sizing through chipset configuration. The same separation must be preserved in driver validation.
- The 830M/830MG datasheet's lack of a fence-register programming definition in the available revision means this audit cannot safely invent the fence-valid bit, register width, number of registers, reset state, or disable sequence.
- Linux i915 register headers and historical driver code are useful corroborating implementation references for the legacy register layout, but they are not Intel hardware authority and cannot override the Intel PRM/datasheet requirement.
- The Intel 810 PRM's FENCE[0:7] definition is specific to the 810 family; it cannot by itself be applied to 830M/830MG or 845G/GL/GV.
- A successful pointer/bounds check against graphics_memory_size does not prove that the aperture access is linear or untiled.

### Required Gen2 implementation gates

1. Identify each supported Gen2 PCI ID and map it to the exact Intel chipset/GMCH family and stepping. Do not use one generic Gen2 register profile for 810, 815, 830, and 845.
2. Obtain the exact Intel 830M/830MG and 845G/845GL/845GV PRMs, datasheets, specification updates, and relevant stepping errata. Record document number, revision, date, and the applicable device IDs.
3. Verify the exact legacy fence register map, count, access width, valid/enable encoding, and reset behavior from Intel authority before reading or writing the registers. No fence writes are permitted based only on Linux header constants or a neighboring chipset's PRM.
4. Establish the active graphics aperture base/size, GTT or AGP translation state, stolen/pre-allocated memory boundaries, framebuffer allocation ownership, and CPU mapping attributes from the chipset documentation and Haiku kernel mapping path.
5. Prove that the selected scanout allocation is linear for CPU access. If fence state is unknown, nonzero, unreadable, or cannot be safely disabled, do not expose the CPU 2D engine.
6. Add device-family-specific pure validation tests for BAR/range arithmetic, aperture bounds, framebuffer pitch/format, fence-state interpretation, and memory lifetime. Add register-access tests only after the exact hardware definitions are authoritative.
7. Validate modeset, panning, DPMS, suspend/resume, clone teardown, and primary accelerant teardown so no CPU renderer can access a replaced or unmapped aperture.
8. Keep the CPU-only policy: no GPU BLT, render-ring, or BCS submission from the 2D hooks. Do not describe CPU framebuffer rendering as tear-free; the existing scanout copy path can still tear.

### Current implementation status

- Implemented: Gen2–Gen5 CPU 2D engine advertisement fails closed in `cpu_framebuffer_is_valid()`.
- Implemented: all-generation modeset/CPU-renderer serialization through `engine_lock`.
- Not implemented: authoritative Gen2 fence interpretation/disable, device-specific Gen2 aperture validation, and hardware validation.
- Not claimed: full Gen2 display initialization, cursor, overlay, backlight, EDID/DDC, or tear-free presentation.

This section is an audit update, not a Gen2 enablement change. Keep the Gen2–Gen5 engine-count gate until every required hardware and lifecycle condition is proven.


## Intel GART aperture mapping audit — CPU access and remaining Gen2 gates

The GART implementation has now been traced through the generic AGP/GART manager
and the Intel bus implementation. This narrows (but does not close) the Gen2
CPU-surface question.

### What the current Haiku code actually maps

- `intel_extreme_init()` calls `gGART->map_aperture()`, then copies the
  returned aperture base and size into shared driver state.
- The Intel GART provider maps the display device's graphics-memory BAR
  (`GMADR`) into a CPU area. It requests write-combining memory first and
  falls back to the default memory type if that mapping fails.
- The same provider maps the GTT page table, enables the GTT, and initializes
  non-stolen GTT entries to a scratch page. The CPU-visible aperture is
  therefore not a direct pointer to a contiguous allocation of physical RAM:
  it is a CPU mapping of the graphics aperture whose GPU/GMCH translations are
  controlled by GTT entries.
- The generic GART allocator creates a contiguous aperture virtual range and,
  unless `B_APERTURE_NEED_PHYSICAL` is requested, allocates a vector of wired
  pages. `Aperture::BindMemory()` installs one GTT entry per page, in aperture
  order. With `B_APERTURE_NEED_PHYSICAL`, it instead allocates a physically
  contiguous page run. The CPU aperture address is contiguous in either case;
  the backing physical pages need not be contiguous in the ordinary case.
- The Intel GTT entry helper uses generation-specific encoding. For Gen2/Gen3
  it currently writes the low 32-bit physical page address plus the valid bit;
  the later generation paths add high-address and cache-control fields. The
  Gen2 PTE encoding, cache policy, and interaction with CPU write-combining
  must still be checked against the exact 830/845 documentation before
  enabling CPU rendering there.
- The generic GART API exposes the aperture base, physical base, size and
  reserved size, but does not expose a readback/validation API for the
  per-allocation GTT PTEs. The driver can prove its own allocation bounds; it
  cannot currently prove from this API that every active PTE still maps the
  expected backing page.

### Consequences for CPU-only 2D

A contiguous CPU pointer into the GMADR aperture is expected by this design,
and a scatter-gather backing allocation is not by itself evidence of a broken
linear CPU view: the GTT makes the aperture pages appear consecutively. The
existing CPU rasterizer must nevertheless remain gated until the selected
display plane's surface format, pitch, base address, tiling/linear mode and
fetch behavior are verified for each chipset family. The CPU mapping's cache
attributes and the chipset-specific GTT PTE format must also be validated.

The CPU-only policy remains in force. This audit does not enable GPU BLT/BCS,
does not establish that a vblank-synchronized copy is tear-free, and does not
authorize Gen2–Gen5 CPU raster hooks. The current `Generation() < 6` rejection
is retained.

### Additional architectural limitation

The Intel GART provider stores its active bridge/display/GTT/aperture state in
a single static `sInfo` object and explicitly documents that only one AGP
bridge is supported. The Intel graphics driver can enumerate multiple devices,
but this GART provider is not a per-device multi-bridge implementation. Any
multi-adapter claim must account for this limitation.

### Remaining evidence required before relaxing the Gen2 gate

1. Confirm the 830M/830MG and 845G/GL/GV GTT entry bit layout and required
   cache attributes from their own Intel documentation.
2. Confirm the aperture mapping's CPU memory type and required ordering rules
   for these chipsets; do not extrapolate Haswell/SNB rules.
3. Confirm the actual primary-plane base, pitch, pixel format and linear/tiled
   selection for each supported device/revision.
4. Verify the selected plane scans from the same GTT-mapped surface the CPU
   writes, including mode changes and teardown.
5. Add targeted tests for page-order mapping, allocation bounds, PTE retirement
   and display-reference lifetime; retain fail-closed behavior if any
   prerequisite cannot be observed.

### Source paths reviewed

- `src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp`
- `src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`
- `src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp`
- `src/add-ons/accelerants/intel_extreme/engine.cpp`
- `headers/private/graphics/AGP.h`
- `docs/develop/busses/agp_gart/ReadMe.rst`


### GART reserved-prefix unbind correction

The audit found and fixed a generic GART teardown bug in
`Aperture::UnbindMemory()`. `BindMemory()` advances the base and reduces the
size when an allocation overlaps the reserved stolen-memory prefix; unbind
previously advanced the base but iterated over the original allocation size.
That could clear GTT entries beyond the allocation's actually bound tail,
including entries owned by a later allocation. The loop now uses the adjusted
tail size, matching the bind range. Commit:
`db2f95eb94f11644df428cd11dc35db28ea2c977`.

The GART test harness was updated to use the current `free_memory` and
`bind_aperture` API signatures. Its test allocator now resolves area-backed
pages under `GART_TEST`, and a reserved-prefix regression case records the
unbind offsets to verify that only the bound tail is retired and the following
allocation remains untouched. The test has been added but has not yet been
built or run in this session.


## GART bind/unbind failure and backing-page lifetime hardening

A second lifecycle defect was found while extending the reserved-prefix test:
`BindMemory()` returned immediately after a page-map or `bind_page()` failure,
even if earlier pages in the same allocation had already been installed. The
caller could then free the backing pages while a prefix of GTT entries still
referenced them.

The generic GART manager now:

- Tracks the successfully bound prefix and attempts to unbind it when a later
  page-map or bind operation fails.
- Flushes the GART TLB after a successful partial rollback.
- Marks the allocation as still bound if rollback itself fails, so deletion
  retries the owned range.
- Makes `DeleteMemory()` return the unbind status and refuse to release backing
  pages or remove the allocation record when unbinding fails. A caller can retry
  `free_memory()`; the aperture destructor logs and retains backing pages rather
  than freeing memory still potentially referenced by GTT entries.
- Cleans up newly created `bind_aperture()` allocations after a failed bind,
  while preserving caller-owned reserved allocations.
- Corrects the `GART_TEST` physical-base path to inspect the backing area rather
  than the aperture virtual address.

The GART tester now includes three focused cases: reserved-prefix crossing
unbind range, rollback after a mid-allocation bind failure, and retention/retry
when unbind initially fails. These are source-level regression tests only; they
have not been compiled or executed in this environment.

## 845G ATTBASE is not the integrated-graphics GTT PTE specification

Intel's 845G/845GL/845GV datasheet, document 290746-002, defines Device 0
ATTBASE (B8h) as the base of the Graphics Aperture Translation Table in main
SDRAM. It also specifies that APEN must remain disabled until the aperture
range and translation table are initialized, and that ATTBASE changes require
the GTLB to be disabled. These are important AGP aperture rules, but ATTBASE
must not be conflated with the integrated graphics GTT register/table mapped
by Haiku's Intel GART provider. The 845 datasheet section reviewed here does
not establish the integrated-graphics GTT PTE bit layout or CPU cache policy.
No Gen2/Gen3 PTE encoding or cache-mode change is authorized from ATTBASE alone.

The current CPU-only rendering policy and Gen2–Gen5 fail-closed gate remain
unchanged.


## Intel GART MMIO register addressing correction

The Intel GART provider's MMIO base in `intel_info` was typed as
`vuint32*`, while the register constants (including
`INTEL_PAGE_TABLE_CONTROL = 0x2020`) are byte offsets. Expressions such as
`registers + INTEL_PAGE_TABLE_CONTROL` therefore scaled the offset by four
before the volatile 32-bit access. The base is now byte-addressed
(`uint8*`), so PGTBL_CTL is accessed at MMIO byte offset 0x2020 as specified
by Intel's graphics register map. The fix is limited to the Intel GART
provider's register base; GTT entries remain a `uint32*` array and continue
to use dword indexing.

The Intel 845G/GL/GV datasheet also confirms that GC.GMS bits 6:4 select
preallocated graphics memory (512 KB, 1 MB, or 8 MB for documented enabled
encodings), while GC.GMEMS bit 0 independently selects the GMADR aperture
size (128 MB or 64 MB). The current GART helper groups 830 and 845 devices
under a shared legacy profile. Its default handling for zero/reserved GMS
encodings and the 830 local-memory-only encoding still needs a device-specific
audit; no assumption is made that all encodings share the same meaning.
