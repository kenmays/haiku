Alder Lake kernel-boundary audit
================================

Scope
-----

This audit asks whether Alder Lake CPU-only 2D scanout support requires
changes to the Haiku kernel or can be implemented in the existing
intel_extreme kernel driver, GART provider, and accelerant.

The target must be split by display generation:

* Alder Lake-S uses the Gen12 / Display IP12 family.
* Alder Lake-P uses Display IP13 and must not be admitted through the
  Tiger Lake Display IP12 validator.

This is a kernel-boundary audit, not an enablement claim. Alder Lake remains
fail-closed until the platform-specific display sequence and scanout state
are validated.

Findings from the Haiku kernel interfaces
-----------------------------------------

The current kernel exports the following SMP facilities in
`headers/private/kernel/smp.h`:

* `smp_cpu_rendezvous()`
* `smp_broadcast_ici()`, `smp_multicast_ici()`, and
  `smp_multicast_ici_interrupts_disabled()`
* synchronous and asynchronous ICI flags
* `call_single_cpu()` and `call_single_cpu_sync()`

These are sufficient building blocks for ordinary CPU callbacks and TLB
shootdowns. They are not, by themselves, a documented system-wide exclusion
protocol for arbitrary CPU access to a device aperture. Cherryview's special
stop-machine-style GGTT update requirement therefore remains a separate
problem; it must not be generalized to Alder Lake without platform evidence.

The Intel kernel driver already owns PCI configuration access, MMIO register
mapping/access helpers, interrupt handling, and its power helper layer.
The kernel driver source contains generation-specific interrupt paths and
maps register blocks for the accelerant. No Alder Lake-specific requirement
has been established that needs a new generic kernel interrupt or MMIO API.

The GART provider remains the boundary for GGTT allocation and page binding.
Before Alder Lake admission, audit its existing 64-bit PTE writer, page
binding/unbinding, flush/invalidation semantics, and memory lifetime against
the Alder Lake GGTT chapter. Do not infer that the Cherryview 64-bit format
or its update serialization applies to Alder Lake merely because both use
Gen8+ style GGTTs.

Display requirements that belong in the driver
-----------------------------------------------

Linux i915's Alder Lake-P-specific code is useful implementation
corroboration, not normative authority:

* ADL-P takes a distinct path from the generic Gen12 MBUS initialization.
* ADL-P has distinct DBOX credit values and a documented workaround
  (Wa_22010947358) in the watermark programming path.
* Generic Gen12 DBUF tracker initialization is skipped for ADL-P in the
  cited i915 implementation.
* Display power-domain ownership and sequencing are platform-specific.

These are display programming and power-sequencing requirements. They do not
automatically require a new Haiku kernel API: the existing Intel kernel
driver maps the device registers and the accelerant can program documented
display registers under its existing serialization. A kernel change becomes
necessary only if a verified hardware requirement demands privileged
coordination, power-domain ownership, interrupt semantics, or mapping
lifetime that the current driver interfaces cannot safely provide.

Do not reuse Tiger Lake's DBUF, MBUS, DBOX, or power-well sequence for ADL-P
without checking the corresponding Display IP13 register definitions and
workarounds. Likewise, do not assume ADL-S and ADL-P share all display
sequencing merely because both are marketed as Alder Lake.

Current decision
----------------

No mandatory Alder Lake kernel change has been demonstrated for the stated
CPU-only 2D design. The immediate work is in the Intel driver/accelerant:

1. Keep ADL-S (Display IP12) and ADL-P (Display IP13) on separate validators.
2. Verify Alder Lake GGTT PTE format, GGTT sizing, invalidation, and CPU
   cache visibility against the matching Intel platform documentation.
3. Implement the ADL-P DBUF/DDB/MBUS/DBOX/watermark and power sequence only
   from matching Display IP13 documentation and validated platform rules.
4. Keep GPU BLT and render-engine paths out of the CPU-only 2D hooks.
5. Add kernel changes only if the GART/cache/power/interrupt audit identifies
   a concrete missing contract. Cherryview's SMP rendezvous work is not an
   Alder Lake prerequisite absent equivalent silicon documentation.

Validation required before enablement
-------------------------------------

* Build the affected kernel driver, GART provider, and accelerant targets.
* Run pure helper tests for DDB allocation, slice masks, watermark
  calculations, and all platform admission predicates.
* Validate on representative ADL-S and ADL-P hardware separately.
* Test cold boot, modeset, DPMS, suspend/resume, hotplug, and repeated
  framebuffer allocation/unbind.
* Do not label Alder Lake enabled based solely on compilation or a successful
  helper test. Physical scanout and power-transition validation are required.

References
----------

* Haiku `headers/private/kernel/smp.h` and
  `src/system/kernel/smp.cpp` (current branch): exported SMP/ICI contract.
* Haiku `src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp`
  and `driver.h` (current branch): kernel-side MMIO and interrupt boundary.
* Linux i915 `intel_display_power.c`:
  https://gbmc.googlesource.com/linux/%2B/5e0c67998152bdb91b056160449ee542b86271a5/drivers/gpu/drm/i915/display/intel_display_power.c
* Linux i915 `skl_watermark.c` ADL-P DBOX workaround:
  https://git.zx2c4.com/linux-rng/tree/drivers/gpu/drm/i915/display/skl_watermark.c?id=5709be4c35ba760b001733939e20069de033a697
* Intel Alder Lake-P platform overview:
  https://www.intel.com/content/www/us/en/products/platforms/details/alder-lake-p.html
* Intel Alder Lake-S platform overview:
  https://www.intel.com/content/www/us/en/products/platforms/details/alder-lake-s.html

Intel PRMs/BSpec remain the authority for register definitions, sequencing,
and errata. Linux i915 is corroboration only.
