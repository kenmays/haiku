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

## 11. Linux i915 kernel follow-up: Gen2 hardware-specific behavior

The kernel-side review was extended into the current Linux i915 display and GT sources. This is the layer that owns the hardware details absent from the X.Org DDX.

### 11.1 i830 and i845 are not interchangeable

The current i915 display-device descriptors define distinct platform capabilities:

- i830: pipes A and B; physical cursor and overlay requirements; DVO ports A/B/C.
- i845G: pipe A only; overlay requiring physical memory; DVO ports B/C.
- i85x: pipes A and B.
- i865G: pipe A only.

Haiku previously assigned two pipes to every Gen2 device. It now limits non-mobile Gen2 desktop devices (i845G/i865G) to pipe A, while retaining A+B for i830M/855GM. The PCI device-type table now preserves the mobile identity of i830M and 855GM rather than collapsing them into the same group-only type as their desktop relatives.

This matters because the shared generation number alone does not describe the actual pipe mask. Platform-specific capability data must take precedence over a generic Gen2 assumption.

### 11.2 i830 pipe lifetime

The current i915 display implementation explicitly keeps both i830 pipes enabled. Its transcoder enable/disable paths special-case i830 and do not disable the pipe or its PLL during ordinary modeset transitions. The same source has an i830-specific path to clock a pipe down to 640x480 after disabling a CRTC.

Haiku's `Pipe::Enable(false)` previously disabled the pipe for every generation through Gen5. It now disables the primary plane and waits for vblank on i830, but leaves the i830 pipe enabled. The exception is deliberately restricted to the i830 model; i845G is not given the same pipe-lifetime behavior.

### 11.3 Primary plane self-arming and stale readback

The i915 `i9xx_plane.c` implementation documents two relevant errata:

- On i830/i845, all primary-plane registers are self-arming (ALM040). The driver therefore writes the non-address plane state first, then writes the control/address state to complete the update.
- On i830, register reads can return the last latched value rather than the last written value (ALM026). A readback must not be treated as proof that the most recent plane write has taken effect.

Haiku already uses generation-specific BASE/SURFACE latch writes and readbacks as bus-posting operations. The remaining review requirement is to ensure every i830/i845 plane update sequence is ordered around the self-arming behavior, and that no state verification relies on readback of a write that has not yet latched.

### 11.4 i830 has no panel fitter

The i915 panel-fitter code explicitly reports that i830 does not have the GMCH panel fitter. Haiku's VBT-native timing/scale preflight is gated to Gen3–Gen6, so it does not apply the later LVDS scaling behavior to i830. Do not add i830 panel-fitter programming based on later-generation code.

### 11.5 Gen2 fence register encoding

The current i915 fence code has a dedicated Gen2 writer. It encodes the GTT start, Y-tiling selector, fence size, pitch as `ilog2(stride / 128)`, and the valid bit in the 32-bit fence register. Gen3 and Gen4+ use different writers. This confirms that the Gen2 fence format must not be treated as the Gen3 or 64-bit Gen4+ format.

Haiku's current Gen2 fence clearing (eight 32-bit registers) is consistent with the register-bank shape; it does not implement tiled allocations in the CPU-only scanout path.

### 11.6 Important remaining GTT coherency discrepancy

The Linux GMCH GTT path does more than write PTEs:

- After inserting a PTE, it reads the written GTT entry and invokes the chipset flush callback.
- The 8xx chipset flush performs a system-wide write-back/invalidate (`wbinvd_on_all_cpus()`), sets bit 31 in `I830_HIC` (offset 0x70), and polls until the hardware clears that bit.
- The Linux source comments that `clflush` alone is insufficient, that the magic HIC bit is documented for 855GM, and that it also works on 845G.

Haiku's original `intel_gart.cpp::intel_flush_tlbs()` performed a local-CPU `wbinvd` and skipped the GTT-entry readback for the i830 host bridge. That was not equivalent to Linux's `wbinvd_on_all_cpus()`.

**Implemented follow-up:** the Gen2 path now calls Haiku's exported `call_all_cpus_sync()` with a callback that executes `wbinvd` on each online CPU. The synchronous call ensures all callbacks have completed before the GTT flush returns. Later generations retain the prior local-CPU behavior. This closes the specific local-versus-system-wide CPU cache writeback gap identified in the earlier review.

The Gen2 path still does **not** perform the GMCH `I830_HIC` bit-31 flush/poll sequence, and the i830 host-bridge GTT-entry readback remains skipped. Linux's legacy AGP code labels the register `I830_HIC` at offset `0x70`, says the bit-31 behavior is documented for 855GM, and reports it works on 845G; Linux itself describes support on other Gen2 chipsets as an assumption.

**Intel-documentation distinction:** the publicly available Intel 855GM/855GME GMCH datasheet (document 252615-005) lists a different register, `SHIC`, at Device #0 PCI configuration offset `0x74`–`0x77`; its bit 31 is reserved. That PCI configuration register is not evidence for the Linux `I830_HIC` MMIO register at offset `0x70`. Do not confuse SHIC with I830_HIC or write bit 31 to the SHIC PCI register. The public datasheet does not establish the MMIO HIC bit-31 semantics needed here.

The exact MMIO register block, access method, sequencing, timeout/error policy, and i830M applicability therefore remain unverified against a primary Intel graphics PRM/BSpec source. Keep the HIC operation disabled until that authority is located and the register mapping is confirmed.

**Priority:** high for i830M/845G GTT correctness. The all-CPU writeback is now implemented; verify HIC semantics against the applicable Intel documentation, then implement the remaining chipset flush/readback behavior and test it. CPU-only rendering avoids Gen2 GPU batch submission, but it does not remove the need for correct GTT PTE visibility.

### 11.7 Gen2 batch-buffer TLB workaround (reference only)

The current i915 Gen2 engine code has an i830-specific batch-start workaround:

- It uses a small BLT operation to evict invalid PTE translations from the TLB.
- For non-pinned batch buffers, it copies the batch into a stable scratch buffer before execution.
- It limits this workaround batch to 256 KiB and checks that the scratch allocation is large enough.

This is part of Linux's GPU command-submission workaround, not something to port into Haiku's CPU-only 2D renderer. It is further evidence that enabling Gen2 GPU acceleration without reproducing the complete kernel workaround would be unsafe.

### 11.8 i830 DPLL erratum and partial implementation

The current i915 DPLL implementation cites the Almador erratum: for correct operation of the muxed DVO pins, DPLL VCO enable (bit 31) and DVO 2X clock enable (bit 30) must be set in both DPLL A and DPLL B. Linux keeps these bits enabled in both PLLs on i830. The i915 PLL-enable sequence also sets the other PLL's 2X bit before programming the active PLL, performs the VGA-mode transition, then repeats the enabled DPLL writes with posting reads and warm-up delays.

**Implemented in commit `44ffa571463d12984b0a46e2208f799b036d0bca`:**
- On i830, set the 2X clock bit in the other pipe's DPLL before configuring the active PLL, preserving its other state.
- Use the i830-specific zero/VGA-mode transition and repeated enabled-DPLL writes with posting reads and 150-us warm-up delays.
- Pass output type into the PLL path: Gen2 digital/DVO outputs set bit 30; Gen2 analog and LVDS outputs do not. i830 retains bit 30 for every output because of the erratum.
- Leave non-Gen2 PLL programming unchanged.

The source implementation now has a separate idle-pipe initializer (section 11.9) that programs a valid DPLL and enables each disabled pipe. Together, the startup initializer and this active-pipe path establish both VCOs and both DVO 2X bits when the i830 device starts with either or both pipes disabled. This closes the previously missing source-level dual-PLL initialization path. Hardware validation and a complete register-by-register check against the applicable i830 PRM/BSpec are still required before claiming full erratum closure.


### 11.10 i830M dedicated DVOA is not yet supported by the port probe

The Intel 830M/830MG datasheet (298338-003) explicitly documents three digital interfaces: dedicated DVOA and multiplexed DVOB/DVOC, in addition to analog output. The 830M platform design guide (298339-002, section 7.2.6) says DVOA uses an I2C/GMBUS connection to configure an external TV encoder or TMDS/LVDS transmitter, and a separate DDC2 connection to read display EDID. The same guide notes that DVOA can be left unconnected on some board designs.

Haiku currently logs the DVOA register but its generic DVI fallback probes only ports B and C. `DigitalPort::_PortRegister()` has an A case, but `DigitalPort::_DDCRegister()` has no A mapping, and `DigitalPort::IsConnected()` depends on EDID. Thus the existing code does not discover a DVOA-attached panel/transmitter. Merely adding port A to the DVI loop would be incomplete: DVOA needs separate DDC2 EDID access and I2C/GMBUS transmitter discovery/configuration, and its board routing is optional.

Linux i915's legacy DVO path confirms the board-specific nature: it probes known transmitter devices over I2C, and its comments identify GPIOB as the DVOA panel bus on i830 laptops, while the default external DVO transmitter path uses another GPIO. It also temporarily enables the DVO 2X clock while probing some transmitters. Haiku should not treat DVOA as an ordinary always-present DVI port.

**Resolution path:** identify the i830 GPIO/DDC2 mapping from the 830M design guide and board/VBT data; add separate DVOA DDC2 and transmitter-I2C handling; probe supported transmitter IDs before advertising the connector; then program the appropriate DVOA port and PLL mode. Until then, document DVOA as unsupported rather than claiming full i830M digital-output coverage.

### 11.11 Official 830M clock-source cross-check

The Intel 830 chipset datasheet (298338-003, section 3.1.4) specifies a 48-MHz DCLKREF input to the display PLL, used for 2D/video/flat-panel/DAC. This independently corroborates the 48-MHz reference used by Linux's i830 idle-pipe fallback. The datasheet confirms the clock source, but it does not itself specify the complete 640x480 fallback divisor sequence; that sequence remains Linux implementation evidence and should be cross-checked against the i830 graphics PRM/BSpec.

## 12. Haiku commits from this review

The source review led to these implementation commits on `work/intel-extreme-clean-master-20261216`:

- `e29cf2be63e1db2cc7ed96e33ad728c7711d589e` — distinguish i830 from 845G in the device type.
- `11215da5bfe566d3f40d8d05d8f874639834ece5` — identify i830M separately in the PCI device table.
- `88c2071910188c5cba275fb0ff94f4afc608e062` — keep i830 display pipes enabled during plane/DPMS disable.
- `d0ee1e27f468168da0db8f50e7b848f4cf9fc23c` — encode mobile identity for i830M/855GM.
- `ad56369b07f8fa6787c4ea0e1a6bab466f12fec3` — identify 855GM/855GME mobile PCI IDs.
- `b8e5ba708e5bb90fb85e8ca6769f06d57e4f0b10` — expose only pipe A on desktop Gen2 devices.
- `44ffa571463d12984b0a46e2208f799b036d0bca` — apply the i830 dual-PLL DVO 2X workaround and VGA-mode PLL programming sequence.
- `88eee97d94d9562b75a5fb5096171faebe666f0b` through `d8435c867233ec5d6645d04e1950dc7780ae5602` — initialize both i830 pipes with a safe idle mode and verify scanline progress.

These changes have not been built or tested. The GTT HIC coherency sequence and full i830/i845 self-arming plane-state audit remain open. Idle-pipe initialization and DPLL 2X/VGA sequencing now have source implementations but still require hardware validation; the other PLL's VCO is only guaranteed when its pipe is confirmed enabled or initialized.

### 11.9 i830 idle-pipe initialization and PLL sequencing

The i915 power-well implementation confirms that keeping both i830 pipes enabled is an active invariant, not merely a rule to avoid turning them off: when the i830 display power well is enabled, the driver checks both pipe A and pipe B and initializes either one if it is off.

The current i915 `i830_enable_pipe()` fallback programs an idle 640x480 mode at approximately 25.154 MHz using the 48 MHz DCLKREF and divisors `m1=18, m2=7, p1=13, p2=4, n=2`. It programs FP0/FP1 and pipe timing/source registers, writes the complete DPLL state with VGA mode enabled before switching VGA mode off, repeats the DPLL write after stabilization, performs three posting-read/warm-up writes, enables the pipe, and waits for the scanline to move.

**Implemented follow-up:** commits `88eee97d94d9562b75a5fb5096171faebe666f0b`, `b8408504d5e70b4118ec30c8be48efa101354512`, `1d85b4b87edd151e909f07444049d23135cd8171`, `4c6dd257861eff20e1fc6d8c9a0e1474776d4544`, and `d8435c867233ec5d6645d04e1950dc7780ae5602` add a primary-startup i830 idle-pipe initializer. It initializes each disabled i830 pipe with plane disabled, 640x480 timing/source registers, the i915-verified divisors, the VGA-mode DPLL transition, and a bounded scanline-progress check. Existing enabled pipes are preserved; both DPLL 2X bits are asserted. The initializer runs before port probing/modesetting.

This resolves the source-level missing idle-pipe initialization path, but it is not yet hardware-validated. The scanline timeout, both-pipe cold start, active-pipe preservation, resume, and actual DPLL lock/clock behavior still require i830M testing. The public Intel 830 datasheet confirms the 48 MHz DCLKREF input, but the exact fallback divisor sequence remains corroborated by Linux i915 rather than fully documented in the publicly available chipset datasheet.


### 12.1 Gen2 SMP cache writeback follow-up

Commit `4d7f30f09949c9f7b81e1d3e0152e9144d9e27c5` updates the Gen2 GTT flush to use `call_all_cpus_sync()` and execute `wbinvd` on every online CPU. Commit `688ec7f21ffa7c6b6b9b6f2a9be78d8db1fe430f` adds explicit unused-parameter handling in the callback. This is a source-level implementation only; it has not yet been compiled or exercised on SMP hardware. The HIC flush and exact GTT readback semantics remain open.


### 12.2 i830 DPLL follow-up

Commits `44ffa571463d12984b0a46e2208f799b036d0bca`, `ca97e3ea25f993eb1707ae7746bd42fba7be53e4`, `4e38c6e0062b16d079b9ce8888d171980925bac6`, and `b8fe20421d4dfa417031fb7351a3c0fb7fd2ab72` apply the partial dual-PLL DVO 2X workaround, i830-specific PLL programming sequence, and Gen2 output-aware 2X selection. The implementation preserves the other PLL's existing VCO/divisor state and only sets its 2X bit; it deliberately does not claim to initialize a disabled PLL. The missing idle-pipe initialization remains a separate prerequisite for guaranteeing both DPLL VCOs are valid and enabled. No build or hardware test has been run.


### 12.3 Gen2 DVO clock selection

Commits `ca97e3ea25f993eb1707ae7746bd42fba7be53e4`, `4e38c6e0062b16d079b9ce8888d171980925bac6`, and `b8fe20421d4dfa417031fb7351a3c0fb7fd2ab72` add an output-type argument to `Pipe::ConfigureClocks()`. The Gen2 digital-port modesetting path identifies its output as DVO; the PLL builder now sets bit 30 for i830 (erratum) and for other Gen2 chips only when driving DVO. Gen2 analog and LVDS paths no longer inherit the DVO 2X bit unconditionally. This is based on the i8xx DPLL model and Linux's output-aware clock computation. The precise board routing and firmware-configured DVO mux still require hardware testing.


### 12.4 i830 idle-pipe implementation status

The startup path now initializes both i830 pipes before port discovery. The implementation uses the Linux i915 fallback's 640x480 timings and DPLL divisors, the Intel 830 datasheet's 48-MHz DCLKREF, and a bounded scanline-progress check. It does not enable a primary plane or GPU rendering. This is source-level implementation only; build, cold-boot, resume, and physical i830M tests remain outstanding.
