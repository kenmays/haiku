# Intel Extreme 2D rendering policy and generation audit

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
- Framebuffer modesets now take `engine_lock` on every generation, not only Haswell, so a CPU raster callback cannot race replacement/free of the framebuffer.
- Audit all call sites and public accelerant hooks to ensure no other path submits GPU drawing commands or exposes an asynchronous GPU 2D token.
- Keep display-engine work (cursor, overlay, plane routing, backlight, EDID/DDC, modesetting) separately validated against each applicable Intel PRM and errata.
