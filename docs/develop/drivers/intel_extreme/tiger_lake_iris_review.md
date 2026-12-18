Tiger Lake (Gen12 Xe-LP) review: Mesa Iris findings
====================================================

Scope
-----

Reviewed the Haiku branch `work/intel-2d-gen2-gen12-master` against the
upstream Mesa Iris Gen12/Tiger Lake implementation and Mesa's published
Tiger Lake CI configuration. This is a cross-driver review, not a port of
Iris into Haiku.

Architecture boundary
---------------------

Mesa Iris is a Gallium OpenGL user-space driver. Its Gen12 path assumes a
kernel GPU interface that provides GPU virtual memory, buffer-object
management, command submission, synchronization, and reset/error handling.
Iris does not implement display discovery, panel power, DDI link training,
modesetting, or the kernel's scanout ownership.

The current Haiku Intel Extreme work deliberately uses synchronous CPU
rasterization for 2D and validates a linear primary-plane scanout before
exposing it to CPU writes. Therefore, importing Iris command-stream setup
would not resolve a blocker in that 2D path. Iris is useful as a reference
for a future 3D stack only after Haiku has a compatible kernel GPU execution
interface and memory-management model.

Useful Iris/Gen12 references
----------------------------

* Mesa Iris initializes a 256-byte binding-table alignment mode on Icelake
  through Tiger Lake. This changes the valid pointer bits and requires a
  three-bit shift in binding-table pointers. Do not copy this workaround
  into the CPU-only accelerant; it belongs to GPU descriptor allocation.
* Mesa's Gen12 context initialization includes generation-specific fixed
  function timer settings and other workarounds. These are GPU render/compute
  context state, not display-engine initialization.
* Mesa's Gen12 history includes auxiliary-surface/aux-map handling, 64 KiB
  surface alignment, Gen12 render/depth/stencil surface-state changes, and
  cache-flush handling. Haiku's current linear CPU scanout validator
  intentionally rejects tiled/compressed layouts, so these features should
  remain out of scope until a GPU rendering backend owns those resources.
* Mesa's current CI documentation explicitly includes a Tiger Lake Iris job
  (`-Dgallium-drivers=iris -Dvulkan-drivers=intel -Dtools=drm-shim,intel`).
  drm-shim can reproduce initialization and many userspace tests, but its
  documentation explicitly notes that rendering is no-oped unless backed by
  a simulator. It is not a substitute for physical Tiger Lake testing.

Haiku findings
--------------

### Fixed in this review: DPLL clock-selector register clobber

In `Ports.cpp`, the Tiger Lake DDI A/B clock-routing code used
`config &= TGL_DPCLKA_DDIA_CLOCK_SELECT` and
`config &= TGL_DPCLKA_DDIB_CLOCK_SELECT`. Those expressions retain only
the selector field and clear unrelated DDI/TC clock-routing bits in the
shared register. They must clear only the target selector field:

* DDI A: `config &= ~TGL_DPCLKA_DDIA_CLOCK_SELECT`
* DDI B: `config &= ~TGL_DPCLKA_DDIB_CLOCK_SELECT`

The correction was committed on this branch as
`92c1b35e98a7d25ebe0e505f067af6048493aa5d`
(`intel_extreme: preserve Tiger Lake DPLL routing fields`).

### Remaining Tiger Lake blockers / limitations

1. **DisplayPort link-rate negotiation and activation remain incomplete.**
   `ComputeDisplayPortDpll()` now implements all eight Tiger Lake PRM Vol. 12
   table profiles: 1.62, 2.16, 2.7, 3.24, 4.32, 5.4, 6.48, and 8.1 Gbit/s,
   validating the reference clock and returning the documented P/Q/K and DCO
   settings. `TigerLakePllTest.cpp` now checks all eight profiles against
   the documented divider/DCO values and verifies reconstructed link rates
   for 19.2, 24, and 38.4 MHz reference configurations. The current mode path
   deliberately selects HBR (2.7 Gbit/s) until DPCD capability discovery and
   PHY training are implemented. It must then select the negotiated rate and
   validate payload capacity before programming M/N values.

2. **DP AUX transactions and initial DPCD capability discovery exist, but link training is incomplete.**
   `Ports.cpp` already implements AUX I2C/native transactions and the Gen11+
   AUX power-well request. That plumbing is not a DisplayPort link-training
   state machine: the Tiger Lake mode path still programs DPLL routing and
   generic link M/N values without demonstrating clock-recovery and
   channel-equalization completion. Two AUX failure paths were hardened in
   this review: AUX setup now returns `B_TIMED_OUT` if the power well does
   not acknowledge, and a controller that remains BUSY after the bounded
   wait is no longer overwritten or retried against. The transfer layer now
   rejects short native DPCD reads, preserves actual byte counts for partial
   I2C-over-AUX reads/writes, and exposes chunked 16-byte native DPCD read/write
   helpers with 20-bit address-range validation. The Tiger Lake DDI connection
   probe now reads the 16-byte receiver capability block, validates revision,
   link-rate and legal lane-count fields, records enhanced-framing support,
   and caps the discovered lane maximum to the sink's advertised lane count.
   This is discovery only; it does not change the firmware link configuration.
   The helpers are transport primitives, not link training. Keep firmware-
   configured links intact until a PRM-verified training sequence with bounded
   retries, lane-count/rate negotiation, PHY-specific setup and failure
   rollback is implemented and tested. Do not claim HBR2/HBR3 activation before
   then.

3. **DP PHY/PLL topology and ownership are not yet correct for every port.**
   Tiger Lake PRM Vol. 12 distinguishes combo-PHY DisplayPort, which uses
   DPLL programming, from DP alternate/static/fixed/legacy/native connections
   using a PLL in the PHY; Thunderbolt uses a DPLL. The PRM identifies DPLL0,
   DPLL1, and DPLL4 as display combo-PHY PLLs, DPLL2 as the Thunderbolt PLL,
   and DPLL3 as unavailable to display. The current mode path sends every DP
   SST/MST mode through `ProgramPLL()`, chooses DPLL0 for most ports and DPLL1
   for port G, and has no complete shared-PLL allocation model. It must first
   classify the actual PHY/connector from platform/VBT/FIA information, then
   choose the correct PHY PLL or a free compatible DPLL. Do not treat the
   eight DPLL profiles as proof that all physical DP ports can use them.

4. **Gen12 hardware cursor remains disabled in this branch.**
   `cursor.cpp` returns `B_NOT_SUPPORTED` for generation 12 and above,
   and movement/visibility hooks are no-ops. This is a real Tiger Lake
   feature gap; the software cursor fallback is intentional. Implement the
   universal cursor mode, ARGB buffer, address/alignment, DBUF allocation,
   and update/disable sequencing only after validating the exact Tiger Lake
   display PRM fields.

5. **The Gen12 software-engine scanout path is deliberately narrow.**
   It accepts Tiger Lake display version 12, RGB16/RGB32, linear primary
   planes, and the driver's basic DBUF profile. It rejects compressed/tiled
   scanout and does not yet cover Alder Lake display version 13. This is
   consistent with CPU-only rendering; broaden only with separate
   display-version-specific validation and tests.

6. **Physical validation is still required.**
   Pure helper tests can validate arithmetic and register snapshots, but
   cannot establish correct PHY compensation, power-well handshakes, CDCLK,
   DBUF watermarks, AUX training, vblank behavior, or cursor fetch on real
   silicon. Use Tiger Lake hardware tests and capture register snapshots
   before/after each stage.

Recommended order
-----------------

1. Add HBR/HBR2/HBR3 profile selection and a pure bandwidth/PLL test matrix.
2. Implement and test the Tiger Lake AUX training state machine, with safe
   rollback and no unbounded polling.
3. Implement Gen12 universal hardware cursor support, retaining software
   fallback for unsupported formats or unsafe buffer layouts.
4. Expand the physical test matrix across internal eDP, external DP, HDMI,
   multi-display routing, suspend/resume, and hotplug.
5. Consider Iris/ANV only as a separate future 3D project after the kernel
   execution, VM, synchronization, and reset interfaces exist.

External references
-------------------

* Intel Tiger Lake Open Source PRM, Volume 12: Display Engine, Doc Ref
  `IHD-OS-TGL-Vol 12-12.21`, especially "DisplayPort Mode PLL Values"
  (pp. 177-178), "DisplayPort Mode Combo PHY Programming", and "Enable and
  Train DisplayPort":
  https://kiwitree.net/~lina/intel-gfx-docs/prm/tgl/intel-gfx-prm-osrc-tgl-vol-12-display-engine.pdf
* Mesa Iris Gen12 context setup, including the Icelake-to-Tiger-Lake
  binding-table alignment requirement:
  https://chromium.googlesource.com/external/gitlab.freedesktop.org/mesa/mesa/+/87afa3193eee4c6dbdef4306a7c6ead6a5a4d825/src/gallium/drivers/iris/iris_state.c
* Mesa 26.3.0-rc3 Iris state initialization:
  https://fossies.org/linux/misc/mesa-26.3.0-rc3.tar.xz/mesa-26.3.0-rc3/src/gallium/drivers/iris/iris_state.c
* Mesa drm-shim CI documentation and Tiger Lake job:
  https://docs.mesa3d.org/ci/drm-shim.html
