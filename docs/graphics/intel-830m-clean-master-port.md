# Intel 830M / 845G work reimplemented on clean master

## Branch provenance

This work is based directly on the repository's `master` branch at
`432f1a70fba9a42ce2a0332f9940898437748d4b`. It is not a merge or rebase of
the older `work/haswell-0412-2d-foundation` branch. Intel changes are being
ported as discrete changes so current upstream fixes remain intact.

## Changes ported

The Intel AGP/GART implementation in
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp` now includes:

- i830 bridge 0x3575 uses the fixed 128 KiB GTT backing allocation.
- i830 PGTBL_CTL is decoded with the 32-bit physical-base mask
  `0xfffff000`. A zero backing-table address fails closed; the MMIO PTE
  update alias is not substituted for the backing address.
- i830 PTE updates use the MMIO alias beginning at offset `0x10000`.
  The alias pointer is computed with byte-address arithmetic because the
  MMIO register pointer is a `vuint32*`; ordinary pointer addition would
  scale the offset by four and address the wrong register window.
- The i830 path checks that the MMIO BAR covers the complete 128 KiB alias
  window and does not attempt software readback of the write-only PTE alias.
- i830 scratch and bound physical pages must be 4 KiB aligned and fit the
  supported 32-bit physical-address range. Bind and unbind offsets are
  checked against aperture and GTT bounds.
- GTT mapping areas are initialized to invalid IDs and partial mapping
  cleanup only deletes areas that were actually created. A detached GTT
  mapping is explicitly released if the later aperture mapping fails, and
  the original mapping error status is propagated to the caller.
- The 830/845 stolen-memory decoder distinguishes bridge 0x3575 from 0x2560.
  The 845G no-preallocation encoding is represented as zero bytes;
  unsupported/reserved encodings fail instead of silently becoming 1 MiB.
  830M local-memory-only mode remains unsupported.
- The 830/845 stolen prefix accounts for the chipset-reserved GTT backing
  allocation plus the 4 KiB BIOS popup reservation, using checked
  subtraction. GTT backing bytes, active PTE count, and stolen-prefix page
  count are kept in their respective units and validated before mapping.

## Evidence and limits

The Intel 830 Chipset Family datasheet, Order Number 298338-003, is the
primary authority for 830M/830MG functionality and platform configuration.
It covers the GMS encodings, TSEG placement, DRB memory boundaries,
GMADR/MMADR resources, ATTBASE, the 2D engine (section 5.4.4), dual display
pipes (5.4.5), hardware cursor planes and hotspot behavior (5.4.6), and
display/DDC capabilities (5.5). In particular, Intel documents two 64x64
hardware cursors assignable to either pipe, with indexed and true-color
formats. This establishes feature capability, not safe register programming
or driver readiness.

The datasheet's integrated-graphics PCI configuration section does not
provide the register-level PGTBL_CTL/GTT programming detail needed to prove
the i830 GTT backing-table and update-alias implementation. The Intel 810
PRM's GTT update-alias description is adjacent-family evidence; historical
Linux i8xx code corroborates the use of the 0x10000 MMIO PTE-update alias for
830M/845G. Direct 830M register-level documentation is still needed to
close that evidence gap. The implementation therefore remains conservative
and does not enable Gen2 CPU framebuffer rendering or hardware cursor.

Although Intel documents a 2D BLT engine for this chipset, no GPU BLT/BCS
drawing is added: the project policy is CPU-only 2D rendering for every
generation.

The i830 has a 128 KiB backing GTT allocation even in 64 MiB aperture mode.
That backing allocation contains 32,768 dword slots, while a 64 MiB aperture
has 16,384 active 4 KiB PTEs. The code uses the fixed backing allocation for
the chipset's reserved storage geometry and derives the active entry count
from the aperture size. These are different quantities and must not be
substituted for one another. Historical Linux i830 AGP code explicitly
records that the 64 MiB mode still requires a 128 KiB GATT while selecting
16,384 active entries. This is strong implementation corroboration, not an
Intel normative specification. Additional hardware-reserved entry
semantics, if any, still need confirmation from a direct 830M/845G graphics
programming reference.

## Experimental CPU-only raster testing enabled; GPU features remain disabled

- Gen2 830/845-class CPU framebuffer rendering is now enabled experimentally
  for hardware testing. The engine count is advertised from chipset capability
  before the first modeset; engine acquisition then requires a live framebuffer
  with validated linear format, pitch, alignment, aperture offset, and bounds.
  Gen3-Gen5 remain gated off pending their own chipset-specific review.
- The CPU blit and rectangle-invert paths issue a full locked atomic barrier
  before reading the write-combining GMADR aperture. This avoids requiring
  MFENCE on legacy Pentium III-M systems; engine release/idle retains SFENCE
  to drain CPU stores before completion is published.
- A dedicated I830CpuRasterTest target now exercises 8/16/32-bit linear
  surfaces, 64-byte pitches, aperture offsets, fill, invert, overlapping
  screen blits, and invalid-surface rejection. It is added to the Jamfile but
  has not yet been built or executed.
- This is not yet hardware-validated; verify WC behavior, screen-to-screen
  reads, display stability, and mode transitions on physical i830M systems.
- The current Haiku app_server no longer queries or invokes the legacy
  accelerant 2D engine hooks. The driver exports these hooks for direct
  accelerant clients and hardware-test utilities, but enabling them in the
  desktop drawing pipeline would require a separate app_server reimplementation.
  Haiku removed that integration because it was dead code, could be slower
  than software drawing, and caused double-buffering/flicker and antialiasing
  problems. Do not silently re-enable it as part of the driver-only test path.
- Hardware cursor remains disabled for i830 until exact A/B register blocks,
  physical-address constraints, image layout, position encoding, pipe routing,
  and latch/disable sequences are verified.
- No GPU BLT/BCS drawing is introduced. The project policy remains CPU-only
  2D rendering.
- i830-specific Pipe A-before-first-Pipe B modeset sequencing, legacy
  backlight behavior, EDID/DDC, suspend/resume, and reset handling remain
  outstanding.

## Validation

These changes have been committed to the clean branch, but no Haiku build,
unit test, emulator run, or physical 830M/845G hardware test has been
performed in this environment. Do not treat PCI-ID recognition or successful
source commits as proof of working hardware support.

## i830M reference document register

The following is the current public reference set located for this work.
Revision numbers and publication dates identify document revisions, not the
date of the web mirror or crawler.

### Intel primary sources

1. **Intel 830 Chipset Family: 82830 Graphics and Memory Controller Hub
   (GMCH-M) Datasheet**, January 2002, Order Number **298338-003**.
   Public copy:
   https://e-nexty.dxp.nexty-ele.com/en/product_files/download?lc_code=ja&maker_code=INT&product_file_id=705503&product_id=2425659&product_part_number=82830MP
   This is the principal 830M/830MG source. Relevant sections include:
   - 2.6–2.7: integrated graphics and display interfaces.
   - 4.5.3: 830M/830MG integrated graphics PCI configuration registers
     (Device #2, including GMADR/MMADR).
   - 5.4.4: 2D engine and BLT capability overview.
   - 5.4.5: planes, engines, and dual-display pipe assignment.
   - 5.4.6: dual hardware cursors, cursor formats, and hotspot behavior.
   - 5.5.1–5.5.3: analog output, DDC, DVO, and simultaneous display.
   - 5.7.9: internal graphics power states.
   Important limitation: this datasheet does not expose a full register-level
   graphics PRM for PGTBL_CTL/GTT alias programming. Searching its text for
   PGTBL_CTL yields no match.

2. **Intel 830 Chipset Family Platform Design Guide**, October 2001,
   Order Number **298339-002**.
   Public copy:
   https://datasheet.datasheetarchive.com/originals/distributors/Datasheets-14/DSA-278715.pdf
   This is a board/platform design guide, not a graphics programming manual.
   Use it for platform topology, signal routing, memory, AGP, display-port
   electrical/design constraints, and power design. It does not replace the
   GMCH-M datasheet for functional register semantics.

3. **Intel 830M Chipset Family datasheet revisions 298338-001, -002, and
   -003** are indexed in public archives. Revision -003 (January 2002) is
   the latest located revision and explicitly differentiates 830MP, 830M,
   and 830MG SKUs. Use -003 as the baseline; earlier revisions are useful
   only to understand historical changes, not as the current authority.
   Archive index:
   https://www.datasheetarchive.com/?q=82830

### Adjacent-family Intel reference (corroboration only)

4. **Intel 810 Chipset Family Programmer's Reference Manual**, November 1999,
   Revision 1.0, Order Number **298026-001**.
   Public copy:
   https://downloads.bl4ckb0x.de/download.intel.com/design/chipsets/manuals/29802601.pdf
   This is the directly located Intel graphics PRM with detailed
   register-level descriptions of the legacy GTT update alias and PGTBL_CTL.
   Its text describes GTT entries updated through the MMIO alias at
   0x10000–0x1ffff, with write-only dword/qword access, and a 64 MiB aperture
   using 16K active 4 KiB PTEs (64 KiB of PTE data). It is **i810**, not
   i830M. Treat these details as adjacent-family corroboration until verified
   against i830M-specific documentation or silicon behavior.

5. **Intel 82845G/82845GL/82845GV GMCH Datasheet**, October 2002,
   Order Number **290746-002**.
   Public copy:
   https://bitsavers.org/components/intel/_dataSheets/290746-002_845G_845GL_845GV_Chipset_200210.pdf
   This is an adjacent later chipset, not an 830M manual. It is useful for
   comparing GMCH/IGD configuration, DRAM/stolen-memory controls, AGP
   aperture translation (ATTBASE), and the evolution of display and graphics
   interfaces. Do not conflate its AGP ATTBASE with the internal graphics
   PGTBL_CTL/GTT mechanism.

### Official software and historical implementation references

6. **Intel 830M Chipset Family Graphics Driver for Windows XP**, version
   14.7, dated 2004-08-31, listed on Intel's support page:
   https://www.intel.com/content/www/us/en/support/products/81531/graphics/legacy-graphics/graphics-drivers-for-intel-82830m-graphics-and-memory-controller-hub-gmch.html
   This is an official historical binary driver package, not a public
   programming specification. It may be useful as a behavior/compatibility
   reference where a legally available package can be inspected.

7. **Linux i830 AGP/GART implementation**, historical kernel source:
   https://git.zx2c4.com/linux-rng/tree/drivers/char/agp/intel-agp.c?id=d02e30c31c57683a66ed68a1bcff900ca78f6d56
   The i830-specific setup table explicitly pairs a 128 KiB GATT allocation
   with 16,384 active entries in 64 MiB mode. It is strong implementation
   corroboration for the backing-size/active-entry distinction, not an Intel
   specification.

8. **Linux intelfb documentation**:
   https://docs.kernel.org/fb/intelfb.html
   This describes the historical Linux framebuffer driver's supported
   chipset family and runtime options. It is implementation documentation,
   not an Intel authority.

9. **Linux i810 register definitions**:
   https://codebrowser.dev/linux/linux/drivers/video/fbdev/i810/i810_regs.h.html
   These definitions identify the source PRM as Intel 810 PRM 298026-001.
   Use only as an implementation cross-check.

10. **Freedesktop Intel chipset reference notes**:
    https://dri.freedesktop.org/wiki/Intel/
    Useful for high-level pipe/output capability comparison across i8xx
    generations. It is secondary documentation and must not override Intel.

### Unresolved document gap

No publicly accessible, i830M-specific graphics Programmer's Reference
Manual (with complete MMIO register descriptions, PGTBL_CTL semantics,
GTT PTE format/update behavior, display-plane registers, cursor register
latching, and modeset sequencing) was located in this search. Intel's
datasheet itself points to the *Intel 830M PC10 Product Requirements* for
some dual-display constraints and says to contact an Intel representative.
That document should be requested if obtainable. Until an i830M-specific
register authority is found, i810 PRM register details remain explicitly
adjacent-family evidence, and potentially unsafe register programming stays
disabled.


## Pipe A / Pipe B and first-overlay activation review

The i830 display evidence must be interpreted narrowly:

- Intel's 830M datasheet (298338-003, section 5.4.5.1) documents two display
  pipes and says the analog port is restricted to Pipe A while DVO outputs
  may use either pipe. This is a routing/capability restriction; it does not
  itself specify a universal rule that Pipe A must be enabled before Pipe B
  can be enabled for normal scanout.
- The historical X.Org 2.1.0 change notes explicitly record an i830
  first-use limitation: Pipe B cannot be lit the first time unless Pipe A is
  running. The surrounding changes are in the Xv/overlay path, including
  keeping Pipe A active when enabling the overlay for the first time.
- Linux 3.2 i915 `intel_overlay.c` is more specific. Its
  `i830_activate_pipe_a()` workaround is called by `intel_overlay_on()`
  only for i830. The comment says Pipe A must be enabled to change control
  registers. The helper checks the actual PIPEACONF enable bit, temporarily
  sets a 640x480 mode on Pipe A when needed, enables it, and the caller
  deactivates Pipe A after the overlay-on command sequence. This is a
  historical software workaround, not a general modeset sequencing
  specification for all Pipe B scanout.
- Freedesktop's IntelRegisters page is useful for register-map discovery,
  including PIPEACONF at 0x70008, PIPEBCONF at 0x71008, and the plane-to-pipe
  select bit. The page explicitly describes itself as an unsystematic
  community reference; it is not normative Intel documentation.
- Current Haiku `overlay.cpp` writes the overlay state and submits
  `COMMAND_OVERLAY_ON` on first display, but does not contain an
  i830-specific Pipe A activation workaround. Its Pipe selection is set to
  zero (Pipe A). This path therefore deserves a separate i830 overlay
  review. It is not evidence that ordinary Pipe B modesetting is broken.

### Decision

Do not add a blanket Pipe A enable before every Pipe B modeset. The strongest
corroborated defect is scoped to the i830 overlay's first activation/control
register programming. A safe Haiku fix needs to preserve the user's current
Pipe A mode and DPMS state, avoid a disruptive synthetic mode if possible,
and restore state on every success and failure path. The Linux temporary
640x480 workaround is not suitable for blind copy/paste into Haiku.

Before enabling or changing this path, inspect the Haiku command queue
overlay lifecycle, the exact i830 PIPEACONF/plane/port register offsets and
write restrictions, and the original X.Org patch history. No i830 overlay
activation change is made in this commit.


## Reimplementation of the prior Intel work branch

The Intel changes from `work/haswell-0412-2d-foundation` were reimplemented
on the clean `master`-based branch without importing its divergent commit
history. The source branch was 1,387 commits ahead of its merge base and
49 commits behind current `master`; its net change set contained 88 files.

- Ported the final Intel-related source, header, documentation, and test
  contents for 85 paths in one clean-baseline snapshot commit:
  `f7b74e00b67cf2189b7e17645690e01cb999dd98`.
- Ported the Intel modeset implementation separately, retaining the current
  master Broadwell framebuffer-offset condition:
  `75443b4d73219f59fa411cea3ee5a3a3885b60de`.
- Did not copy the source branch's `AGENTS.md` policy edit.
- Did not replace `intel_gart.cpp`: the clean branch already contains the
  i830-specific GTT fixes plus additional safe mapping-state initialization,
  byte-addressed MMIO pointer arithmetic, active-PTE versus backing-storage
  geometry validation, failure cleanup, and error propagation. The source
  branch's older version would regress those safeguards.
- The port includes the CPU-only 2D engine policy for every generation,
  E-EDID/DDC changes, generation-aware PCI identification, display/PLL and
  backlight work, Haswell sprite lifecycle and validation, cursor capability
  audits, GART tests, and app_server modeset transition safeguards.

The source branch's final Intel-related tree and the reimplemented branch
now match for the ported paths; the intentional source-tree difference is
`intel_gart.cpp`, where the clean-branch implementation is retained. The
clean branch remains based directly on current `master` and does not inherit
the old branch's 1,387-commit history.

No Haiku build, unit tests, emulator run, or physical Intel hardware test was
performed as part of this reimplementation. The PCI ID catalogue imported
from the old branch covers Gen2 through Gen11; later-generation IDs through
Xe2-LPG remain a separate extension task.


## i830M GTT initialization and display follow-up (2026-12-16)

The clean-master implementation was re-audited against the actual call path and
additional Intel/legacy-driver evidence. This uncovered and corrected an
initialization-order defect that was not visible in the earlier static GTT
geometry review:

- The graphics driver calls the GART `map_aperture()` interface with a zero
  size. The i830 GART path previously calculated active PTE entries and
  validated the aperture before it had copied the framebuffer BAR size into
  `info.aperture_size`. The i830 path therefore rejected a zero-sized
  aperture before mapping could complete. Aperture BAR base/size resolution
  now happens before GTT geometry calculation.
- For bridge ID 0x3575, the active aperture size is now decoded from the
  GMCH graphics-control `MEMORY_MASK` field (64 MiB or 128 MiB), and the BAR
  must cover that configured size. This keeps active PTE count tied to the
  chipset's configured aperture rather than an assumed default.
- After enabling the GMCH graphics aperture, the driver reads back GGC and
  rejects initialization if the enable bit did not latch. It also checks
  the i830 `PGTBL_CTL` base and enable-bit readback before writing scratch
  PTEs. Failed checks release the mappings established for that aperture.
- The i830 primary display-plane control path now follows the documented
  legacy-driver erratum workaround: if DSPACNTR is disabled, it temporarily
  enables the plane, writes the desired control fields while enabled, waits
  1 ms, and leaves the plane disabled for the subsequent framebuffer update.
  The modeset path preserves the original DPMS plane state: it quiesces an
  active primary plane around stride/base replacement and restores it only
  after the new framebuffer address has been committed.
- Analog output on the 830/845 group now explicitly prefers Pipe A. This
  follows the Intel 830M datasheet restriction that its analog port is Pipe A
  only; flexible DVO outputs can then be assigned after that fixed preference.

### Evidence used for these changes

- Intel 830 Chipset Family GMCH-M Datasheet, 298338-003, sections 5.4.5 and
  5.5: planes/pipes/ports and the analog Pipe A restriction:
  https://e-nexty.dxp.nexty-ele.com/en/product_files/download?lc_code=ja&maker_code=INT&product_file_id=705503&product_id=2425659&product_part_number=82830MP
- Historical Linux i830 AGP/GART code: fixed 128 KiB GATT even in 64 MiB
  aperture mode, with 16,384 active entries for that aperture:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/ralf/linux/%2B/linux-2.5.54/drivers/char/agp/intel-agp.c
- Linux intelfb's i830M DSPACNTR erratum sequence (temporary enable, write
  control fields, 1 ms delay, disable before stride/base, then enable for
  scanout):
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux.git/%2B/1da177e4c3f41524e886b7f1b8a0c1fc7321cac2/drivers/video/intelfb/intelfbhw.c
- Current Linux i8xx GTT implementation checks GMCH enable readback and
  documents the PTE valid/system-cached flags. Haiku continues to use the
  uncached valid PTE form for the conservative CPU-rendering path:
  https://sources.debian.org/src/linux/6.1.4-1/drivers/char/agp/intel-gtt.c

### Remaining limitations

These source changes close the identified aperture-size ordering defect and
add the verified display-plane/analog-routing behavior. They do not close the
missing i830M-specific public graphics PRM gap. In particular, the available
Intel 830 datasheet still does not fully specify the register-level
PGTBL_CTL/GTT update-alias contract, PTE cache semantics, all plane timing and
latch requirements, or complete cold-start/resume sequencing. Adjacent i810
PRM and Linux source remain corroboration rather than normative i830M
register authority.

The Gen2-Gen6 CPU-only raster gate has now been opened behind active
framebuffer validation, but no Haiku build, unit tests, emulator boot, or
physical Intel hardware test has yet been performed. Do not call this
hardware-validated support. Physical testing must verify write-combining
reads/writes, scanout stability, overlap blits, and mode/DPMS transitions.
GPU BLT/BCS drawing and i830 hardware cursor remain disabled. Gen3-Gen5
CPU raster remains gated pending separate validation.


## Gen2-Gen6 CPU-only raster enablement and Gerrit review (2026-12-16)

The requested scope is now Gen2 through Gen6. The CPU raster hooks remain
synchronous and do not submit GPU BLT/BCS drawing commands. Engine acquisition
continues to reject missing, non-linear, misaligned, unsupported-format, or
out-of-aperture framebuffer surfaces.

### Haiku Gerrit history reviewed

- Gerrit change 8616, "app_server: drop legacy 2D hardware acceleration"
  (2024-11-30), records the upstream decision to remove the legacy app_server
  call path. Its rationale includes lack of active use, poor performance on
  older systems, and rendering/flicker/double-buffering problems. This work
  therefore does not reconnect the old app_server drawing hooks. The driver
  accelerant hooks are kept as a separate low-level/test interface.
  Review: https://review.haiku-os.org/c/haiku/+/8616
- Gerrit change 5752, "intel_extreme: hdmi max data rate in VBT could be used
  to limit refresh rates" (2022-10-20), is relevant to Gen2-Gen6 display-mode
  testing rather than CPU raster. It uses VBT link limits to constrain mode
  refresh rates when the HDMI bandwidth is lower than the monitor range.
  Review: https://review.haiku-os.org/c/haiku/+/5752
- The 2020 intel_extreme tester call described the supported/stability baseline
  as i845 through Sandy Bridge and requested real-device boot/native-mode and
  GLTeapot/vsync testing. This is useful historical validation context, but
  does not constitute test evidence for the new CPU raster callbacks.
  Discussion: https://discuss.haiku-os.org/t/call-for-testers-intel-extreme-driver/9200

The Gerrit review host's live change pages were not retrievable in this
research pass; change 8616 was identified through its Gerrit-generated
commit notification archive. No claim is made that every historical Gerrit
change touching intel_extreme has been exhaustively reviewed.

### Generation-specific findings and corrections

- Gen2/Gen3 use 32-bit fence registers. Gen2 and 915-class Gen3 have eight
  entries at 0x2000. 945/G33/Pineview add entries 8-15 at 0x3000. The reset
  touches only registers defined for the detected chipset.
- Gen4/Gen5 use sixteen 64-bit fence entries at 0x3000. Gen6 relocates the
  64-bit bank to 0x100000. The accelerant now invalidates these fence entries
  before CPU framebuffer drawing, clearing both halves for 64-bit entries and
  reading back the final entry to flush posted MMIO writes. This prevents
  firmware-left tiling fences from transforming CPU writes to a framebuffer
  expected to be linear.
- Gen2-Gen4 primary planes can be routed to either pipe. Pipe enable now
  explicitly selects the pipe matching the plane and, on Gen4, clears the
  corresponding tile-offset register before enabling the linear plane. This
  avoids inheriting cross-routed or tiled plane state from firmware.
- Gen2-Gen4 modesets now disable both primary planes before legacy port/pipe
  reprogramming and latch the disabled state through BASE (Gen2/3) or SURFACE
  (Gen4). For 915/945/i965-class paths, stride and framebuffer base are set
  before DPMS re-enables the planes. The 830/845 group retains its distinct
  plane-enabled stride workaround: it powers the pipe/plane, temporarily
  quiesces the primary plane fetch, updates stride/base, then restores the
  previous enable state.
- The GART's former generic MMIO+2 MiB GTT assumption was incorrect for
  several legacy platforms. Gen3 945/G33/Pineview now use the dedicated
  GTT BAR (BAR 3); i965/i965M use the GTT window after the 512 KiB MMIO
  register block; G4x/Ironlake and later retain their +2 MiB window.
  Each selected window is checked against the reported BAR size before
  mapping. Legacy 32-bit PTE platforms reject physical page addresses above
  4 GiB instead of silently truncating them; G33/Pineview and Gen4+ use their
  documented high-address PTE encoding. The scratch page is checked against
  the same address-width constraint.
- The CPU raster test now passes a framebuffer-relative pointer, matching
  the accelerant ABI: shared_info.frame_buffer already points at
  graphics_memory + frame_buffer_offset. The surface offset remains part of
  aperture bounds validation and must not be added a second time by the
  raster helper.
- Fixed the kernel driver's status-page allocation output argument. The
  allocator now receives the address of shared_info.status_page rather than
  the pointer value, so a successful allocation can publish the returned
  virtual address.

### References used for the cross-generation register audit

- Linux i915 register definitions document the fence banks and offsets for
  Gen2/Gen3, Gen4/Gen5, and Gen6:
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/i915_reg.h
- Linux GTT mapping logic corroborates the 512 KiB i965 window and +2 MiB
  G4x/Ironlake/Gen6 window:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/tip/tip/+/refs/heads/perf/urgent/drivers/char/agp/intel-gtt.c
- The 2026 MacBook4,1 investigation documents the dedicated Gen3 GTT BAR,
  i965 window, GTT entry geometry, and inherited Gen4/5 fences. It is
  independent field evidence, not an Intel normative document:
  https://kvantos.github.io/posts/haiku-on-macbook41/

### Validation status

The source now enables CPU-only accelerant engine hooks for Gen2-Gen6,
provided the active framebuffer passes validation. The dedicated raster test
has not been compiled or run, and no Gen2-Gen6 physical hardware test has
been performed. The register-location and fence-reset changes must be
validated on representative 830/845, 915/945, i965, Ironlake, and Sandy
Bridge systems before claiming stable support. Display cold-start, EDID,
DPMS, resume, and backlight behavior remain separate validation areas.


## Gen2-Gen6 concrete resolution ledger (2026-12-16)

This section supersedes earlier statements in this document that Gen3-Gen5
CPU raster hooks were still gated. The current branch advertises the
CPU-only accelerant raster hooks for Gen2-Gen6, subject to live-surface
validation. It does not claim desktop app_server acceleration or GPU BLT.

### Resolved in source

| Area | Concrete implementation | Scope |
|---|---|---|
| CPU 2D | Fill, invert, span fill, and overlap-safe blit use the validated CPU framebuffer path; no BLT packets or render-ring work is submitted. | Gen2-Gen6 |
| Fence state | Clear only the generation-specific fence banks before linear CPU writes: Gen2/915 at 0x2000; 945/G33/Pineview add 0x3000 entries; Gen4/5 at 0x3000 as 64-bit; Gen6 at 0x100000 as 64-bit. | Gen2-Gen6 |
| Plane routing | Explicitly select the intended pipe for Gen2-Gen4 primary planes; clear Gen4 tile offset for linear scanout. | Gen2-Gen4 |
| Plane latch sequence | Disable and latch legacy planes before port/pipe reprogramming; use BASE latch for Gen2/3 and SURFACE latch for Gen4. | Gen2-Gen4 |
| 830/845 exception | Keep the separate i830/845 plane-control and stride sequence; do not apply the generic disabled-plane stride update to this group. | 830/845 |
| GTT window | Use the dedicated BAR3 window for Gen3 945/G33/Pineview; MMIO + 512 KiB for i965/i965M; MMIO + 2 MiB for G4x/Ironlake/Gen6. Validate each window against BAR size. | Gen3-Gen6 |
| GTT PTE width | Reject >32-bit physical pages on Gen2 and 915/945; use the 36-bit encoding on G33/Pineview and Gen4+. Validate scratch-page addressability too. | Gen2-Gen6 |
| Framebuffer lifetime | Allocate and validate the replacement surface before releasing the previous one; serialize raster callbacks during the transition; retain allocations if rollback cannot be confirmed. | Shared path |
| Status page | Pass the allocator the address of the status-page field so the returned virtual address is stored. | Kernel driver |

### Exact generation matrix

| Generation | Chipset families in this pass | Fence bank | GTT mapping class | Primary-plane sequencing |
|---|---|---|---|---|
| Gen2 | 830/845, 852/855/865, 915G (the 915 PCI family is treated as Gen3 by the device table) | 8 x 32-bit at 0x2000 | i830 fixed backing / legacy GTT path | 830/845 special case; other Gen2 legacy BASE latch |
| Gen3 | 915/945, G33, Pineview | 8 x 32-bit at 0x2000; 945/G33/Pineview add 8 x 32-bit at 0x3000 | 915 BAR-based; 945/G33/Pineview BAR3 | BASE latch; stride/base programmed before DPMS restore |
| Gen4 | i965/i965M, G4x | 16 x 64-bit at 0x3000 | i965 +512 KiB; G4x +2 MiB | SURFACE latch; explicit pipe routing and tile-offset clear |
| Gen5 | Ironlake | 16 x 64-bit at 0x3000 | +2 MiB GTT window | Existing PCH/FDI modeset path; no legacy Gen2-4 plane sequence |
| Gen6 | Sandy Bridge | 16 x 64-bit at 0x100000 | +2 MiB GTT window | Existing SNB/PCH modeset path; no legacy Gen2-4 plane sequence |

The 915 family naming is a source of ambiguity: Intel/Linux commonly refer to
915 as Gen3, and the device-generation table is authoritative for the code
path. Do not infer generation solely from a product marketing name.

### Remaining concrete blockers (not marked resolved)

1. **No build result.** The current branch's changes have not been compiled
   against Haiku headers/toolchain. The raster test has not been built or run.
2. **No hardware result.** There is no cold-boot, native-resolution,
   DPMS-cycle, suspend/resume, or tearing result from physical Gen2-Gen6
   machines. The code is not yet validated support.
3. **Gen2 documentation gap.** The publicly located 830M datasheet does not
   provide the full register-level PGTBL_CTL/GTT update-alias and display
   latch specification. i810 PRM and Linux source are corroboration, not
   substitutes for the missing 830M PRM.
4. **GTT cache attributes.** The legacy PTE cache-control policy remains
   conservative and needs generation-by-generation confirmation against the
   applicable Intel PRM and memory coherency requirements. Do not change
   cache bits based only on a newer-generation example.
5. **Vblank/latch confirmation.** The Gen2-Gen4 modeset currently makes a
   bounded vblank wait after requesting the plane-disable latch but does not
   make successful interrupt delivery a hard prerequisite. The wait helper
   explicitly allows timeout when DPMS has disabled output interrupts.
   Hardware validation must determine whether the disable latch is confirmed
   through a valid status/polling path on each chipset; a timeout cannot be
   interpreted as proof that the register update latched.
6. **Single-pipe SKUs.** 845G has one display pipe while 830M supports two.
   The generic legacy setup still has shared A/B register handling. Before
   claiming full 845G coverage, audit every B-plane/B-pipe MMIO access against
   the 845G register map and ensure absent blocks are not touched.
7. **Output and panel support.** EDID/DDC, VBT fallback, LVDS sequencing,
   PWM/backlight, HDMI bandwidth filtering, and external display routing are
   separate from CPU raster enablement. Their presence in source does not
   establish correct operation on every Gen2-Gen6 board.

### Authoritative and corroborating references for this ledger

- Intel Mobile 945 Express Chipset Datasheet, document 309219-006, section
  10.5.2 (planes and display-plane operation):
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/mobile-945-express-chipset-datasheet.pdf
- Intel's Skylake/Kaby Lake/Tiger Lake plane register descriptions are not
  evidence for Gen2-Gen6 register semantics; they are useful only to
  illustrate why stride/surface double-buffering and flip-latch behavior
  must be checked per generation. Fuchsia's register annotations cite the
  corresponding Intel PRM page numbers:
  https://fuchsia.googlesource.com/fuchsia/+/HEAD/src/graphics/display/drivers/intel-display/registers-pipe.h
- The Freedesktop Intel chipset reference records the differing pipe counts
  and output topology of 830M, 845G, and 915/945 families. It is secondary
  documentation:
  https://dri.freedesktop.org/wiki/Intel/

### Resolution decision

The source-level changes listed as resolved above are retained. No speculative
register writes have been added in this pass to force an unverified latch,
invent a vblank polling bit, or touch a potentially absent 845G B-pipe block.
Those changes require the exact 830/845 and generation-specific PRM register
definitions or hardware traces. The next safe code change must be driven by
those sources, then compile-tested, rather than treating a guessed register
sequence as a fix.


## Gen2–Gen6 display-resolution follow-up

The resolution audit found that the EDID decoder already reads bounded E-EDID extension blocks and aggregates CTA detailed timings, but the shared `create_display_modes()` path only enumerated base-block detailed timings. It therefore discarded CTA-861 detailed timings. The mode-list builder now adds those CTA detailed timings, including pixel clock, active dimensions, sync offsets/widths, totals, sync polarity, and interlace state.

The legacy PLL search also had an unsafe failure path: Gen2–Gen6 port setup could proceed with no valid divisor result, and the 9xx search entered the debugger when no divisor was found. The PLL calculation API now reports success/failure, initializes the candidate result, and returns failure instead of entering the debugger. Analog, LVDS, and SDVO mode setup now reject a requested timing when no valid PLL divisor can be calculated. This is an important safety prerequisite for accepting more modes; it does not itself increase a chip's electrical pixel-clock limit.

### CTA Short Video Descriptor progress

CTA Video Data Blocks are now decoded into a separate bounded SVD list, rather than relying on the small diagnostic data-block cache. This preserves advertised VIC bytes across multiple CTA extensions and prevents later video blocks from being lost merely because eight diagnostic records have already been retained. The EDID regression test now checks SVD aggregation across two CTA extensions.

The common mode builder now expands the following CTA-861 progressive VIC timings into explicit pixel-clock/blanking/sync modes when the display advertises them: VIC 1–4, 16–19, and 31–34. These entries use CTA timings, not generated CVT/GTF approximations. The port's existing mode-check hook still needs to validate each timing against the selected Intel pipe, PLL and physical output.

This is a deliberately limited first VIC table, not full CTA coverage. Interlaced VICs, VICs outside this subset, fractional-rate variants, YCbCr/deep-colour link bandwidth, HDMI VSDB VICs, and DisplayID timings remain unsupported by this enumeration path. Do not interpret the presence of a VIC in EDID as proof that every Gen2–Gen6 output can transmit it.

### Legacy pipe timing validation

The Gen2–Gen6 mode-list path now applies a non-destructive timing-format filter
before advertising modes. It rejects zero or out-of-range active dimensions,
totals beyond the legacy 13-bit timing encoding, invalid sync ordering, and
pixel clocks outside the initialized global PLL frequency range. The Gen3
VBT-only LVDS fallback additionally retains its panel-native resolution cap.

This filter is intentionally limited to what the shared legacy pipe timing
register format and initialized PLL range can establish. It does not claim
that a mode fits a CRT DAC, SDVO/DVI or HDMI transmitter, LVDS link, DP sink,
or Gen5/6 FDI path. It also does not run the PLL search as a universal mode
predicate: LVDS PLL selection depends on single/dual-link state, and the
current PLL helper reads hardware state for that decision. Connector-specific
bandwidth and PLL selection remain separate work.

### Remaining resolution work

- DisplayID extensions are currently only identified and summarized; DisplayID detailed timing blocks are not decoded into mode entries.
- The shared display-mode sanitizer is still not a substitute for connector-specific validation. The new legacy timing filter checks register-format bounds and the global PLL frequency range only; per-port limits must be enforced against the selected connector, not a single global maximum.
- Mode enumeration now prefers EDID from a port reporting `IsConnected()`, then falls back to any readable port for platforms with unreliable connection detection. It still creates one global mode list from one selected EDID and passes no per-mode output filter to `create_display_modes()`. Consequently it does not yet prove that every advertised mode is valid for the active port, pipe, PLL, or link. A connector-aware mode-list design remains required.

- The common CTA VIC table is currently limited to progressive VIC 1–4, 16–19, and 31–34. The EDID parser retains more SVD values than this table expands; unknown VICs are intentionally not guessed or synthesized.
- DisplayID is still metadata-only. Its raw timing payload is not yet retained in `edid1_info`, and no DisplayID Type I/II/III or DisplayID 2.x detailed timing descriptors are converted to modes.
- LVDS panel fitting and native timing need per-generation validation. The existing VBT native timing path is not a substitute for validating all external connector timings.
- Gen2–Gen6 maximum modes must be qualified separately for CRT RAMDAC, SDVO/DVI, LVDS single/dual-link, and Gen5/6 FDI/PCH paths. The 12-bit active-width and 13-bit total timing fields are register encoding limits, not proof that every output can drive the corresponding maximum mode.
- No build, emulator, synthetic EDID test, or physical monitor test has been run for these latest changes.

The Intel 945 documentation, for example, distinguishes output-specific capabilities: its analog output and integrated LVDS have different limits, and the supported LVDS resolution varies by chipset SKU. The 945 family datasheet lists SXGA+/UXGA/QXGA support by model and notes the OEM mode tool for other refresh/resolution combinations. Those limits must not be generalized to every Gen3 device.

### PLL rejection before legacy output-link changes

The AnalogPort, DigitalPort, and LVDS modeset paths now calculate the
requested pipe PLL divisors before enabling the panel fitter or starting FDI
link setup/training. A mode with no valid legacy pipe PLL therefore fails
before those output-link side effects begin. LVDS validates the actual
hardware timing (the VBT panel timing when scaling is active), rather than
only the requested framebuffer timing.

This is not full connector-aware mode validation. The mode list is still
global and is not filtered independently for each connected output. HDMI
maximum data rate, SDVO/DVI transmitter limits, DisplayPort sink/source
link capacity, and Gen5/Gen6 FDI lane capacity still need non-destructive
per-port checks. The DisplayPort modeset path also requires a separate
ordering review because its link programming differs by generation.

### FDI link-capacity guards

`Pipe::SetFDILink()` now rejects zero-lane, over-four-lane, zero-link-rate,
and zero-pixel-clock inputs before M/N calculations. It computes the
available payload rate using 64-bit arithmetic and the FDI 8b/10b payload
factor (8 payload bits per 10-bit symbol), then rejects a mode whose
pixel-clock-times-bits-per-pixel exceeds that capacity. This prevents
division by zero and prevents invalid or undersized FDI configurations from
being written to the M/N registers.

This is a final programming guard, not yet a complete advertised-mode
filter: `FDILink::PreTrain()` still chooses the link parameters during
modesetting, and the mode-list builder does not yet run an equivalent
non-destructive per-port calculation. DisplayPort source/sink link rate
discovery and Gen4's fixed 4-lane/270 MHz assumption also remain unresolved.


## DisplayPort sink capability and FDI capacity guards (2026-12-16)

The Gen4 and Gen6 legacy DisplayPort modeset paths now read the sink's
DPCD receiver-capability bytes at addresses 0x00000–0x00002 before writing
the DisplayPort M/N registers. The code requires a valid DisplayPort 1.0-or-
newer DPCD revision, a legal advertised lane count (1, 2, or 4), and sink
support for the fixed 2.70 Gbit/s rate currently programmed by these paths.
Gen4's implementation still assumes four lanes; Gen6 validates the active
source lane count against the sink's advertised maximum. Gen4 pipe timings
are programmed only after the sink capability check succeeds.

This is a safety guard, not full DisplayPort link negotiation. The driver does
not yet select 1.62 Gbit/s when a sink lacks 2.70 Gbit/s support, change the
source lane count to match a lower-capability sink, or filter the global mode
list by each connector's complete source/sink capabilities. Such sinks may
be rejected even when a lower-rate configuration could carry the requested
mode. DPCD reads also depend on a working AUX channel and a powered sink;
failure is treated as unknown capability and fails the modeset closed.

The FDI pre-training path now rejects null/zero timing inputs, zero or
unrepresentable FDI link frequency, invalid color depth, TX/RX lane-count
mismatch, and modes whose 5%-margin payload requirement exceeds the
BIOS-configured active lane capacity. Capacity arithmetic uses 64-bit
intermediates and rounds required lanes upward. The current BIOS-configured
lane count is preserved because the driver's FDI training sequence remains
disabled; this change does not enable or claim successful FDI training.

No build, unit test, emulator run, or physical DP/FDI hardware test has been
performed for these guards. Validate DPCD reads on DP and eDP hardware,
including AUX power sequencing, and test both legacy PCH FDI and Sandy
Bridge/Ivy Bridge configurations before treating these paths as hardware
validated.


The Gen4 fixed-link path also rejects modes whose 24-bpp payload plus the
5% spread-spectrum margin exceeds the four-lane 2.70-Gbit/s link payload.
The Gen6 bandwidth calculation now uses 64-bit arithmetic and upward
rounding, avoiding 32-bit overflow at large pixel clocks. FDI pre-training
now validates the BIOS-configured TX and RX lane counts, computes the
required lane count with 64-bit arithmetic, and rejects zero/invalid
bandwidth or insufficient active lanes. The DisplayPort modeset caller now
propagates failures from FDI pre-training, FDI link-capacity setup, and link
training; it no longer continues pipe programming after one of those steps
fails. Panel-fitter programming is deferred until link setup succeeds.

These are fail-closed guards around the existing fixed-link/BIOS-configured
paths. They do not implement automatic DP link negotiation, FDI retraining,
or connector-specific mode-list filtering.


## Follow-up: FDI error propagation and eDP receiver validation (2026-12-16)

The analog, LVDS, and DVI/HDMI legacy port modeset paths now share a checked
FDI setup helper. It stops immediately when FDI pre-training, M/N setup, or
link training fails. These paths no longer continue to program pipe timing
and clocks after an FDI failure. The LVDS path performs its FDI validation
before powering down the panel, preserving the existing panel power state
when validation fails.

The eDP path now validates its active BIOS-programmed link against the panel's
DPCD receiver capabilities. It accepts only the source link rates represented
by the driver's existing 1.62 and 2.70 Gbit/s settings, verifies the active
lane count, and rejects an invalid eDP PLL reference-clock encoding instead
of silently assuming 2.70 Gbit/s. The existing M/N capacity validation still
runs after this capability check.

This remains validation of the existing BIOS-selected configuration, not
full link negotiation. The driver does not select a lower rate or lane count
when the BIOS configuration exceeds the receiver's capabilities. Connector-
specific mode-list aggregation/filtering is also still outstanding. No build,
unit test, emulator, or physical hardware test has been performed.



## Multi-connector EDID mode-list audit (2026-12-16)

The current mode-list implementation is deliberately still single-EDID:

- `create_mode_list()` probes connected ports first and stores the first
  successful EDID in the single `gInfo->edid_info` field. If none is
  connected/readable, it falls back to any readable port and then the VESA
  boot EDID.
- `accelerant_info` has one EDID buffer and one `has_edid` flag. The
  `sanitize_display_mode()` path also uses that single EDID for monitor
  range constraints.
- The common `create_display_modes()` API accepts exactly one
  `edid1_info*`, creates a new cloneable area, and returns one list. It
  cannot currently consume an array of EDIDs or retain which connector
  advertised each mode.
- `Port::IsConnected()` implementations can call `HasEDID()`, which may
  perform the initial EDID read and cache the result in that port. This
  makes a connected-port scan useful, but it does not provide a safe
  connector-aware validation policy by itself.

A naïve union of per-port mode lists would improve candidate-mode coverage,
but it would also put modes advertised by one output into the global list
for every output. The global mode proposal/sanitize API does not carry a
selected connector, and a single `gInfo->edid_info` cannot correctly apply
several monitors' range limits. Therefore a union alone would not be a
complete or safe connector-aware solution.

The next implementation step should separate two concepts: (1) a global
candidate list built from the union of valid timings advertised by connected
outputs, with exact-timing deduplication; and (2) per-port, non-destructive
capability validation at the point where a port is selected for modesetting.
That validator must cover the port's EDID range limits plus transmitter and
receiver limits (HDMI/VBT maximum data rate, SDVO/DVI clock limits, DP
source/sink link capacity, and the relevant FDI path). The selected port
must be explicit; probing a mode by calling `SetDisplayMode()` is unsafe
because that routine programs hardware.

The existing `create_display_modes()` allocation contract also needs to be
respected: each call creates an independent cloneable area. An aggregation
implementation must release temporary areas on every success and failure
path, allocate the final list with overflow-checked sizing, preserve the
mode-list area shared with cloned accelerants, and avoid treating one
monitor's range limits as universal. No aggregation code is added in this
audit because the current public mode-list hooks do not yet identify the
target connector. This is an architectural boundary, not a claim that
multi-connector enumeration is complete.



## Shared-mode programming policy: per-port validation boundary (2026-12-16)

A follow-up inspection of `intel_set_display_mode()` confirms that the
accelerant currently calls `IsConnected()` and then
`SetDisplayMode()` on every connected port, using the same requested
timing. A failure on any one port aborts the modeset and triggers rollback.
Consequently, the first-connected-port EDID mode list is not merely
incomplete enumeration: it can advertise a timing that a second connected
output cannot accept, causing the combined modeset to fail.

This also clarifies the immediate safe validation point. Each port must
validate the requested timing before its first hardware write, and the
accelerant should preflight all connected ports before allocating/replacing
the framebuffer or beginning any port programming. The current
`SetDisplayMode()` methods are not suitable as preflight callbacks because
they change PLL, FDI, panel-fitter, port, and pipe state. A new
side-effect-free `Port::ValidateDisplayMode()` contract is required, with
per-port implementations for:
- EDID range limits and any advertised maximum pixel clock;
- analog DAC and legacy DVO/SDVO/DVI/HDMI transmitter limits, including VBT
  HDMI maximum data rate where present;
- DisplayPort/eDP source and DPCD sink rate/lane capacity;
- the platform's FDI lane/rate capacity where that port traverses FDI;
- generation-specific PLL and timing-register representability.

The validator must not treat a missing EDID as a zero-valued range limit:
absence of EDID means the monitor constraint is unknown, while hardware
limits still apply. It must also distinguish a connector that is connected
but has no EDID from a disconnected connector, and must not perform AUX/DDC
transactions from a generic mode proposal callback.

No speculative preflight API is introduced in this change. The existing
port classes do not yet expose enough common capability data to implement
all these checks correctly, and a partial validator that reports success
without checking a connector's transmitter path would give a false safety
guarantee. The next code change should introduce the side-effect-free
contract and implement it incrementally, starting with the shared
generation-independent timing/EDID checks before adding transmitter-specific
limits.


## Side-effect-free per-port timing preflight (2026-12-16)

Each connected port now receives a validation call before cursor retirement,
framebuffer replacement, DPMS changes, or output programming. The base
Port::ValidateDisplayMode() implementation rejects malformed timing geometry
and, through Gen6, timings that exceed the legacy pipe timing register field
widths. It also checks every monitor-range descriptor in that port's already-
cached EDID: maximum pixel clock, horizontal scan frequency, and vertical
field frequency. Frequency comparisons use cross-multiplied integer arithmetic
to avoid truncation. Interlaced modes are accounted for as field-rate timings.

The validator deliberately does not initiate DDC or AUX transactions. If a
port has no successfully cached EDID, its monitor range is unknown and is not
treated as zero; common timing-geometry checks still apply. IsConnected() can
populate the EDID cache during the existing connected-port scan, so preflight
uses data already acquired by connection detection without adding bus I/O.

This is only the first preflight layer. It does not yet validate analog DAC,
SDVO/DVI/HDMI transmitter limits, VBT HDMI maximum data rate, DP/eDP source
and sink link capacity, FDI capacity, or per-port PLL feasibility. Those
remain required before the validator can be considered a complete connector
capability check. No build, unit test, emulator, or physical hardware test
has been performed for this change.


## Legacy analog and TMDS PLL preflight (2026-12-16)

AnalogPort and DigitalPort now override ValidateDisplayMode() and run the
same legacy compute_pll_divisors() search used by their modeset paths, using a
local copy of the requested timing. This rejects modes for which the existing
legacy pipe PLL search cannot produce divisors before the modeset starts
retiring surfaces or changing hardware. HDMIPort inherits the DigitalPort
check. The calculation does not program the PLL; it is a feasibility check
only.

This does not establish an independent DAC or TMDS transmitter ceiling, and
it must not be read as proof that every analog, SDVO, DVI, or HDMI transmitter
can carry every PLL-valid timing. The parsed VBT child_device_config currently
contains signaling flags and DP link-rate fields but no common, trustworthy
HDMI maximum-data-rate value exposed to this validator. A hard-coded universal
clock limit would be unsafe across generations and external encoders. DP/eDP
and DDI ports use different link/PLL paths and are not covered by these two
overrides. Connector-specific bandwidth preflight and authoritative per-SKU
limits remain outstanding. No build, unit test, emulator, or physical hardware
test has been performed.

## LVDS and legacy DisplayPort mode preflight (2026-12-16)

- LVDS preflight now mirrors the hardware timing choice made by
  `LVDSPort::SetDisplayMode()`: Gen3–Gen6 systems with VBT data validate the
  VBT native panel timing for scaled modes, and the requested timing for a
  native-resolution mode. It checks timing geometry, cached monitor ranges,
  and the LVDS PLL calculation before framebuffer replacement or modeset
  programming. Invalid or incomplete VBT panel timing is rejected.
- Legacy DisplayPort preflight now checks the mode's payload against the
  source link configuration already programmed by firmware. The Gen4 path
  uses its existing fixed four-lane, 2.70-Gbit/s, 24-bpp configuration. The
  Gen6/Gen7 path reads the active source lane count, link-rate selection for
  eDP, and programmed color depth, then applies the same 8b/10b payload
  calculation and 5% reserve used by the modeset path.
- These validators are side-effect-free: they do not issue AUX/DDC traffic or
  alter registers. DP sink DPCD capabilities are still checked later during
  link setup, so an AUX failure or an insufficient sink capability can still
  fail after the generic preflight. Dynamic DP link training/rate negotiation
  remains unimplemented. DDI (Gen8+) has a separate validation path and is
  not covered by this legacy DP validator.
- No build, unit test, emulator, or physical-hardware test has been run for
  these changes.
