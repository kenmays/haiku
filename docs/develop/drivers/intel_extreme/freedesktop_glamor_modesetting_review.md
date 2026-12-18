Freedesktop Glamor and Xorg modesetting review
================================================

Scope
-----

This review compares the Haiku `intel_extreme` accelerant on
`work/intel-2d-gen2-gen12-master` with the Freedesktop Glamor 2D acceleration
layer and the Xorg `modesetting` DDX. These are architectural references;
they are not Intel hardware programming authorities. Intel PRMs remain the
authority for Intel display, memory, cursor, and PHY register behavior.

References
----------

* Freedesktop Glamor overview:
  https://wiki.freedesktop.org/Software/Glamor/
* Xorg modesetting driver manual (upstream source):
  https://cgit.freedesktop.org/xorg/xserver/tree/hw/xfree86/drivers/modesetting/modesetting.man
* Xorg Developer Conference 2022, DRI3 and modesetting without Glamor:
  https://indico.freedesktop.org/event/2/contributions/60/attachments/66/107/XDC-20220-DRI3-modesetting-without-glamor.pdf
* Xorg modesetting driver source:
  https://gitlab.freedesktop.org/xorg/xserver/-/tree/master/hw/xfree86/drivers/modesetting
* Glamor source:
  https://gitlab.freedesktop.org/xorg/xserver/-/tree/master/glamor

Architecture comparison
-----------------------

### Glamor

Glamor is an X server rendering layer. It implements 2D operations using
OpenGL ES/OpenGL and shaders, normally representing pixmaps as GL textures
and rendering through framebuffer objects. It is hardware-independent at
the X-server interface, but depends on a working EGL/GL implementation and
the lower-level buffer and synchronization interfaces.

Glamor is therefore not a CPU raster library and not a replacement for an
Intel display driver. Its acceleration path depends on Mesa and the GPU
execution stack. The Xorg Glamor documentation describes a framebuffer
software fallback for operations that cannot be completed by its GL path;
that fallback can involve mapping/copying buffers and is not equivalent to
Haiku's direct CPU writes into a validated scanout allocation.

### Xorg modesetting DDX

The modesetting DDX is a generic Xorg driver for devices with a kernel
modesetting (KMS) driver. It discovers and configures outputs through DRM
KMS interfaces, manages display modes and framebuffer objects, and uses
Glamor by default when the required GL stack is available. Its manual
documents a non-Glamor shadow-framebuffer path as well.

The important division is:

* DRM/KMS owns display resources, connectors, encoders, CRTCs, framebuffer
  objects, page flips, and vblank synchronization.
* Glamor owns X server 2D rendering through GL.
* Mesa's GL driver owns GPU rendering command generation and submission
  through the kernel graphics interface.
* The kernel DRM driver owns hardware-specific memory management,
  synchronization, modesetting, and display programming.

This layered architecture avoids putting per-generation BLT/render command
construction into the Xorg DDX. It does not imply that Glamor implements
display link training or Intel's display power sequencing.

### Haiku intel_extreme

Haiku's accelerant has a different responsibility boundary: it directly
programs Intel display hardware and exposes the Haiku accelerant hooks.
The current branch deliberately makes all 2D hooks synchronous CPU raster
operations. `engine.cpp` does not submit BLT packets or render-ring work for
2D drawing; it validates the current framebuffer and writes pixels to that
linear surface. The ring-buffer code remains present for other command
users, but is not the 2D drawing backend.

This is a coherent design for the stated CPU-only 2D goal. The most relevant
Glamor/modesetting lessons are about strict ownership boundaries, explicit
fallbacks, buffer validity, and synchronization—not adopting GL acceleration.

Findings in the Haiku branch
----------------------------

1. **CPU-only rendering is consistently separated from GPU command
   submission.** The engine hooks route blit/fill/invert/span work through
   CPU raster helpers. Engine acquisition validates the framebuffer while
   holding the shared engine lock; release and idle paths issue an
   `sfence` before reporting completion. This matches the synchronous
   semantics of the selected architecture. Do not report asynchronous GPU
   completion or BCS/BLT acceleration for these hooks.

2. **The framebuffer validation is appropriately fail-closed, but its
   generation coverage is not yet complete.** The current validator admits
   Sandy Bridge, Ivy Bridge, ValleyView, Haswell, Broadwell, Gen9-Gen11
   Lake-family platforms, and a restricted Tiger Lake/Alder Lake branch.
   Gen2-Gen6 are not admitted by the CPU raster path in the current code.
   Gen12 validation is currently Tiger Lake display-version-12 only in the
   detailed register validator; Alder Lake is rejected there pending its
   distinct display-version-13/DBUF validation. This is an implementation
   coverage gap, not a reason to enable unvalidated writes.

3. **Linear-only CPU scanout is a sensible initial contract.** The validators
   reject tiled/compressed layouts and check plane state, format, pitch,
   offsets, bounds, and (on Tiger Lake) a conservative DBUF/watermark state.
   Keep that conservative rule until each additional layout has its own
   PRM-backed validation and tests. Do not infer CPU addressability from a
   framebuffer handle or surface base alone.

4. **Modesetting and rendering are coupled through a shared buffer contract.**
   Xorg's DRI3/Present work demonstrates that direct-rendered buffers,
   display presentation, and vblank synchronization are separate interfaces.
   For Haiku, document and enforce the corresponding contract between
   accelerant CPU raster writes, framebuffer mapping/cache policy, modeset
   transitions, and app_server consumers. The existing engine lock is
   important; every path that changes the framebuffer allocation or its
   scanout layout must use compatible locking and must not invalidate a
   surface while a drawing token is held.

5. **The Gen12 hardware cursor remains a distinct display-engine task.**
   Glamor does not solve cursor programming. Xorg modesetting delegates
   cursor operations to KMS; Haiku programs Intel cursor registers directly.
   In this branch, Gen12+ cursor hooks still return `B_NOT_SUPPORTED` or
   no-op, leaving the software cursor active. Implementing the universal
   cursor mode requires PRM-backed buffer format, address/alignment,
   allocation/DBUF, position, and enable/disable sequencing. Do not treat
   Glamor's pixmap textures as a cursor implementation.

6. **A legacy cursor hotspot arithmetic defect was corrected.** The Y
   coordinate in `intel_move_cursor()` was subtracting
   `cursor_hot_x` instead of `cursor_hot_y`. This was corrected in commit
   `3f689d5b5044d6a14ef875cb8668cb9d441c43a6`. This fix affects the legacy
   hardware cursor path; it does not enable Gen12 cursor support.

7. **The display path remains the critical Gen12 workstream.** Glamor is
   irrelevant to Tiger Lake AUX, DPCD discovery, PLL/PHY selection, DP link
   training, CDCLK, DBUF, watermarks, or panel/backlight sequencing. Those
   must continue to be derived from the Intel PRMs and validated against
   hardware. The Xorg modesetting code is useful as a design reference for
   resource ownership and atomic state transitions, but it cannot replace
   Intel's platform-specific register definitions and ordering requirements.

Recommendations
---------------

1. Keep CPU rasterization as the only 2D engine backend across generations.
   Do not add Glamor, Mesa GL, render-ring, or BLT acceleration to this path.
2. Make the CPU framebuffer eligibility decision a small, testable contract:
   supported generation/display version, linear layout, supported pixel
   format, pitch/alignment, complete mapped bounds, and verified cache policy.
3. Close the Gen2-Gen6 gap with chipset-specific GTT/aperture/cacheability
   validation before admitting CPU writes. A generation-number check alone
   is insufficient.
4. Finish Tiger Lake and Alder Lake display validation independently of the
   CPU raster implementation. Keep Gen12 cursor disabled until its complete
   universal-cursor and buffer-allocation path is verified.
5. Treat modesets and framebuffer replacement as transactions: prevent
   concurrent drawing, validate resources before enabling scanout, commit
   state only after hardware readback/acknowledgement, and restore a safe
   prior state on failure.
6. Add unit tests for the pure validation and raster helpers, plus physical
   tests for cache behavior, tearing, vblank, modeset rollback, cursor
   movement, and multi-pipe operation. No build or physical test result is
   asserted by this review.

Conclusion
----------

Glamor and Xorg modesetting validate the general idea of separating a
portable rendering layer from a hardware-facing display layer. Haiku's
current CPU-only 2D approach already takes a different, simpler rendering
route and should retain it. The remaining work is not to port Glamor; it is
to finish the per-generation framebuffer/cache validation and the Intel
display-engine features (especially Gen12 DP training, DBUF/watermarks,
cursor, and Alder Lake display-version-specific handling).
