# Freedesktop Intel graphics driver review for Haiku intel_extreme

Date: 2026-12-16

## Scope and source identity

This review examines the Freedesktop/X.Org `xf86-video-intel` driver, with emphasis on the Gen2 (i830M/845G) through Gen7 code paths that are relevant to Haiku's `intel_extreme` accelerant. The official project is hosted at:

- https://gitlab.freedesktop.org/xorg/driver/xf86-video-intel
- Freedesktop cgit mirror: https://cgit.freedesktop.org/xorg/driver/xf86-video-intel/
- X.Org project description: https://www.x.org/IntelGraphicsDriver/

The code is split into a DDX (X server driver) and the Linux kernel DRM/i915 driver. This distinction is critical: the modern SNA DDX uses DRM/KMS ioctls for display discovery, mode setting, cursor planes and connector properties. It does not independently implement the i830M display register programming, GTT initialization, PLL programming, DP AUX training, or panel power sequencing. Those hardware responsibilities are in the kernel driver. The Linux kernel documentation explicitly describes the Intel Display Driver as shared KMS support for drm/i915 and drm/xe, with its source historically under `drivers/gpu/drm/i915/display`:
https://dri.freedesktop.org/docs/drm/gpu/intel-display/index.html

For source-level review of SNA/Gen2 implementation details, the review also inspected the source snapshot mirrored in `endlessm/xf86-video-intel` (not treated as a distinct hardware authority). The relevant files are `src/sna/gen2_render.c`, `src/sna/kgem.c`, `src/sna/sna_display.c`, `src/sna/sna_driver.c`, and `src/backlight.c`. The official cgit mirror's `NEWS`, `configure.ac`, and `man/intel.man` were used to cross-check feature history and documented behavior.

This is a comparative driver review, not a substitute for the Intel PRM. Register definitions and sequencing copied into Haiku must still be checked against the appropriate generation's Intel PRM/BSpec and Haiku's own MMIO mapping.

## 1. Driver architecture and division of responsibility

The Freedesktop DDX contains several distinct rendering backends:

- SNA (`src/sna`): the modern acceleration architecture, with generation-specific render backends.
- UXA (`src/uxa`): the older GEM-based acceleration architecture.
- Legacy UMS support (`src/legacy/i810`): retained for the much older i810/i815 family when built with UMS.
- The `src/legacy/Makefile.am` in the inspected source snapshot only builds the i810 legacy driver when UMS is enabled. The modern SNA path is a DRM/KMS client.

The SNA pre-initialization opens/claims the DRM device, detects the chipset, initializes GEM state, and then initializes its display layer. SNA's mode layer enumerates DRM connectors, encoders, CRTCs, planes, properties and EDID blobs. The display engine is therefore owned by the kernel. This DDX is a useful reference for policy, fallback, output discovery and buffer lifetime, but it is not a source of direct i830M register sequences.

**Haiku consequence:** use Freedesktop SNA to understand rendering policy and failure handling. Use Linux `drivers/gpu/drm/i915` and Intel PRMs for low-level GTT, display, PLL, link and power sequencing. Do not infer a register value or a hardware ordering from an Xorg abstraction that merely issues a KMS ioctl.

## 2. Gen2 (i830M/845G) rendering path

### 2.1 Gen2 is explicitly accelerated in SNA

`src/sna/gen2_render.c` installs generation-specific GPU callbacks for:

- Render/composite and composite spans.
- Fill rectangles and single-pixel fills.
- Copy and copy-box operations.
- Textured video.
- Render reset and flush.

It marks GPU rendering/spans as preferred. The Gen2 backend is identified in the source as the Almador (Gen2) backend. It defines a maximum 3D surface size of 2048 pixels and maximum 3D pitch of 8192 bytes. Operations that exceed these limits or fail format/operation checks must use fallback paths.

The Gen2 code is not a CPU-only renderer. Some operations first attempt the BLT path, then use the Gen2 3D texture/render path, and then fall back to software if constraints are not met. The copy path explicitly rejects overlap and some pitch/size combinations from its 3D route and calls the BLT/software fallback. The fill path similarly tries BLT for simple operations before using its Gen2 render implementation.

### 2.2 Early Gen2 reliability is a documented special case

The Freedesktop `NEWS` history is unusually important for i830GM/845G:

- The 2012-12-15 notes describe longstanding instability after the transition to GEM and dynamic video memory.
- The notes identify missing CPU-to-GMCH cacheline flushing as one issue and command-stream garbage under memory pressure as another.
- The later stability fix retained dedicated batch pages rather than recycling them for unrelated allocations.
- The code in `kgem_init_pinned_batches()` allocates and pins dedicated batch objects. If pinning fails on Gen2 with an error other than `-ENODEV`, initialization refuses acceleration. The `-ENODEV` exception exists because some kernels began rejecting the pin ioctl arbitrarily; in that case the code falls back to unpinned batch objects.
- The source comment says that failing to pin memory on 830GM/845G can eventually make the machine fail, so the driver treats this generation differently from newer devices.

This is a major warning against copying only the successful command submission path while omitting the memory-lifetime workaround. It also reinforces the safety of Haiku's requested CPU-only 2D strategy: it avoids submitting Gen2 3D/BLT batches and their associated batch-page reuse hazards.

### 2.3 Tiling, pitch and fences in the DDX

The SNA GEM allocator contains generation-specific surface geometry:

- For generations through Gen3, the X-tile geometry is handled specially.
- For Gen2 (`gen < 030`), the allocator uses 128-byte by 16-row tile geometry (2 KiB tile size) for its tiled surface calculations.
- Gen3 uses a different 512-byte by 8-row geometry in this code.
- On pre-Gen3 hardware, tiled offsets are forced to tile-row alignment by using the pitch as the tile-width alignment constraint.
- The surface allocator also applies pitch and height alignment, checks tiled pitch limits (8192 bytes in this old-generation path), and rounds tiled pitch to a power of two.
- The generic allocator uses an 8-byte pitch alignment for older generations, with stricter alignment for scanout and other allocation classes.

The Gen2 SNA code probes tiling/swizzling through GEM ioctls. It considers tiling/fencing usable only when swizzling is known; on pre-Gen5 hardware it also requires physical swizzling to match the reported swizzling. This is a policy decision made using kernel-reported tiling state, not direct programming of fence registers by the DDX.

**Haiku consequence:** the dimensions above are useful cross-checks for old-generation tiled allocation logic, but must not be applied to Haiku's linear CPU framebuffer as if they were universal scanout restrictions. The CPU-only 2D path should continue to prefer linear scanout and avoid introducing tiled CPU surfaces unless the exact PRM and memory-swizzle behavior are implemented and tested. Fence clearing/register counts remain generation-specific PRM matters.

## 3. CPU fallback and acceleration policy

The Xorg manual documents a `Shadow` option that disables GPU RENDER acceleration and forces software fallbacks for most operations, while still permitting scanout updates and hardware video overlay. It describes this as a last-resort measure for systems with severe bugs, including early 8xx hardware. The manual also describes tearing-related synchronization controls and warns that disabling synchronization can result in tearing.

This is not equivalent to Haiku's requested CPU-only 2D model:

- SNA normally prefers GPU acceleration and includes BLT and 3D render paths.
- The documented Shadow option is not a blanket promise that every GPU engine is disabled; the manual explicitly says hardware overlay remains usable.
- Haiku's policy is stricter: no GPU BLT/BCS or GPU 3D 2D-render commands for the CPU-only path. Any future GPU-assisted overlay or video feature must be separately designed and must not silently re-enable 2D acceleration.

The upstream experience supports retaining software fallbacks for unsupported formats, large surfaces, overlapping copies, allocation failures, and wedged devices. It does not justify enabling GPU acceleration on i830M simply because SNA has a Gen2 command emitter.

## 4. GEM, GTT and buffer lifetime

SNA does not implement the GTT page-table programming itself. It queries the kernel for aperture/GTT size, creates GEM objects, sets tiling through ioctls, submits execution buffers, and relies on the kernel i915 driver for GTT placement, fencing and GPU execution.

The reviewed `kgem.c` includes several defensive mechanisms relevant to Haiku design:

- Query kernel capabilities rather than assuming support for BLT, relaxed fencing, LLC, write-combined mappings, userptr, pinned batches, handle LUTs or other features.
- Use conservative fallback values when some older kernels lack a query.
- Separate scanout objects from ordinary reusable objects.
- Track active scanout references so a framebuffer is not recycled while it remains attached to a CRTC.
- Retire requests and throttle before aggressively expiring or freeing objects.
- On execbuffer allocation failure, retire work and clean caches before retrying. A last-resort path disables outputs to release pinned scanout/sprite/cursor buffers before one final submission attempt.
- Avoid CPU-side reuse of BOs with incompatible tiling/swizzle/caching properties.

**Haiku consequence:** retain explicit ownership and lifetime rules around the active framebuffer, cursor, sprite, and status page. The Xorg DDX's kernel-managed GEM lifetime cannot be copied directly into Haiku's accelerant/kernel-driver split. The Gen2 pinned-batch workaround is specific to GPU command batches and should not be misinterpreted as a requirement to pin ordinary CPU-raster framebuffer storage.

## 5. Display, connector and mode handling

SNA's display implementation uses DRM/KMS objects:

- Connector discovery through `DRM_IOCTL_MODE_GETCONNECTOR`.
- Encoder capability discovery through `DRM_IOCTL_MODE_GETENCODER`.
- CRTC enumeration and pipe mapping.
- Connector property and EDID blob retrieval.
- Per-output EDID attachment and per-output mode enumeration.
- Possible-CRTC and possible-clone mapping from encoder capability masks.
- Hotplug/uevent-driven reprobe.
- Link-status monitoring and retraining by reapplying the current scanout when the kernel reports a bad link.
- Mode application through KMS, with a shadow-scanout retry when direct scanout attachment or modeset application fails.

The important architectural point is that the DDX keeps output identity. Its mode-list callback is per output, and the output stores its own EDID, modes, connector properties and connection status. It does not reduce every attached display to one global EDID mode list.

**Haiku gap confirmed:** the current Haiku accelerant design documented in `intel-830m-clean-master-port.md` still has one global EDID buffer/mode list. A naïve union of all connector modes is unsafe because the global mode proposal/sanitize interfaces do not carry the selected connector identity. The long-term solution is connector-aware mode validation and enumeration, not a blind union. The new side-effect-free per-port preflight is a useful interim safety layer, but it does not solve connector-specific mode-list presentation.

The DDX's per-output policy is a useful design precedent. Its actual mode programming remains in the kernel, so it does not establish which register values or timings Haiku must program.

## 6. Cursor and overlay planes

SNA obtains universal-plane information from DRM, classifies primary, cursor and overlay planes, associates planes with CRTCs, and initializes the hardware cursor through `DRM_IOCTL_MODE_CURSOR`. This is again a KMS interface: the kernel owns the actual cursor registers and plane programming.

The source demonstrates several useful principles:

- Query plane capabilities and formats instead of assuming every CRTC has the same overlay/cursor support.
- Keep primary, cursor and sprite/overlay plane state distinct.
- Track cursor state across rotation and modeset transitions.
- Retire or detach scanout resources before freeing their backing objects.
- Use fallback behavior if direct scanout or plane setup cannot be completed.

The Freedesktop DDX cannot be used to prove that a particular Intel generation has a hardware cursor, nor can it provide the cursor register layout. Those questions require the i915 kernel source and the PRM for the exact display generation.

## 7. Backlight and panel control

The DDX's backlight implementation is largely an operating-system interface layer:

- It enumerates Linux `/sys/class/backlight`.
- It prefers an interface associated with the target PCI device when possible.
- It ranks known backlight interfaces, reads `max_brightness` and `brightness`, and clamps writes to the reported maximum.
- It can use a helper process when direct sysfs writes are not permitted.
- It handles backlight uevents and refreshes state.

This is not a replacement for Intel panel-power-sequencing or PWM register programming. The Xorg DDX relies on the Linux kernel's backlight subsystem and i915 panel driver. For Haiku, use the DDX only as a model for user-facing backlight discovery and state handling. PWM frequency, duty cycle, polarity, enable sequencing, PCH split and panel power delays must come from the correct Intel PRM/BSpec and the kernel i915 implementation.

## 8. Generation coverage and applicability

The X.Org manual's documented legacy support list includes i830M, 845G, 852GM, 855GM, 865G, 915/945, 965, G33/G4x and Pineview families. The modern SNA source contains Gen2 through later generation render backends. However:

- This DDX is not a direct display hardware driver for i830M through Gen7; it delegates KMS to the kernel.
- Gen2 rendering support in SNA is a real 3D/GEM implementation, with strict size/pitch limits and exceptional memory-stability workarounds.
- Its Gen2 3D command streams are outside Haiku's CPU-only 2D scope.
- The DDX's source and PCI ID support do not imply support for Xe2-LPG or all newer Intel display generations. The X.Org project documentation describes a legacy X server driver, while modern kernel KMS/display support is maintained separately.
- The Linux i915 kernel driver itself explicitly lists 830M among supported integrated graphics families in its Kconfig help; the oldest i810/i815 and certain SoC families are separate cases.

## 9. Findings mapped to Haiku work

| Area | Freedesktop finding | Haiku action / disposition |
|---|---|---|
| Gen2 2D | SNA enables Gen2 3D and BLT paths, with 2048 maximum 3D dimensions and 8192-byte pitch | Do not port GPU commands. Keep CPU-only 2D hooks and test large framebuffer dimensions independently. |
| Gen2 reliability | 830GM/845G required special cache coherency and dedicated batch-page lifetime handling | Treat any future GPU batch path as unsafe until exact cache flush and lifetime rules are proven. Current CPU-only policy avoids this path. |
| GTT | Xorg delegates GTT placement and page tables to kernel GEM/i915 | Continue auditing Haiku GART/GTT code against PRM and kernel i915; do not copy userspace assumptions as register rules. |
| Fences/tiling | SNA uses kernel-reported tiling/swizzle and conservative pre-Gen5 policy | Keep linear CPU scanout as default. Validate tile geometry and fence register behavior separately per generation. |
| Modes | SNA stores modes and EDID per connector | Long-term Haiku improvement: connector-aware mode lists and validation. Current per-port preflight is interim protection. |
| DP | DDX relies on kernel KMS for AUX and link training | Use kernel i915 DP code and PRM for source-side link state; do not treat DDX as a DP register reference. |
| Cursor/planes | DDX queries KMS plane capabilities and delegates programming | Keep generation-specific cursor/overlay audits against i915 + PRM; do not infer support from DDX cursor initialization. |
| Backlight | DDX accesses OS backlight interface, not PWM registers | Continue Haiku PWM register work from Intel docs and hardware-specific validation. |
| Tearing | DDX documents vblank/scanline synchronization and TearFree/page-flip policy | Review Haiku page-flip/vblank and CPU framebuffer transition sequencing; avoid copying Xorg-specific swap semantics. |

## 10. Recommended follow-up audit order

The Freedesktop DDX review is sufficient to establish its architectural boundaries and the major Gen2 rendering/memory lessons. The next low-level source review should be against the Linux kernel's `drivers/gpu/drm/i915` implementation, organized by the same hardware areas:

1. Gen2/Gen3 display initialization, pipe/plane routing, VGA disable and PLL selection.
2. i830M/845G GTT/GART initialization, stolen memory, page-table programming and fence registers.
3. CPU/GPU cache coherency, batch-buffer workarounds and the historical 830GM/845G memory corruption fixes.
4. LVDS/VBT panel timing, fitter, panel power sequencing and backlight PWM.
5. CRT DAC, SDVO/DVI/HDMI and DP/AUX/link training.
6. Cursor and overlay plane capability, stride, address alignment and latch behavior.
7. Gen4–Gen7 generation-specific differences and later i915 display code only where it informs Haiku's requested coverage.

No Haiku code was changed by this review document. No build, unit test, emulator or physical-hardware test was performed as part of this source review.
