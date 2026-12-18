Xe3 (Panther Lake and Wildcat Lake) support status
====================================================

Scope
-----

This change adds PCI identification and an explicit architecture boundary for
Intel Xe3 integrated graphics. It does not claim working display modesetting,
scanout, hardware cursor, backlight, or 2D acceleration.

Architecture identification
---------------------------

Xe3 is represented by a distinct `INTEL_GROUP_XE3` group and
`INTEL_MODEL_XE3`. `DeviceType::Generation()` returns 15
for this group so Xe3 cannot silently fall through as Tiger Lake/Alder Lake
Gen12. The current Gen12 accelerant paths are not reused for Xe3.

Recognized Panther Lake PCI IDs:

* 8086:B080, B081, B082, B083
* 8086:B084, B085, B086, B087
* 8086:B090, B0A0

Recognized Wildcat Lake PCI IDs:

* 8086:FD80, FD81

The Panther Lake IDs are listed in Intel's Xe GPU supported-hardware table.
The Wildcat Lake IDs are listed in Intel Core Processor Series 3 (formerly
Wildcat Lake) Datasheet, Volume 1, Table 7, and in Intel's Xe driver enablement
patches. The driver does not include unverified engineering IDs.

Fail-closed initialization
--------------------------

The kernel driver recognizes the listed devices, but `intel_extreme_init()`
returns `B_NOT_SUPPORTED` before mapping the GART aperture, allocating
shared display state, or touching display registers. This is intentional:
Panther Lake uses Xe3 graphics and a newer display IP (display version 30.02),
not the Tiger Lake display version 12 programming model used by the current
Haiku accelerant. Wildcat Lake has related but distinct graphics/media IP
versions and also requires its documented display setup.

Linux's Xe driver and shared Intel display code are useful implementation
references, but are not evidence that Haiku's Gen12 register paths are valid
on Xe3. The initial Xe3 Xe-driver enablement explicitly disabled display until
the display patches landed. Later Linux display enablement is a separate
body of work, not a blanket guarantee that the existing Haiku accelerant is
compatible.

Display IP findings from Intel's Xe3 enablement
------------------------------------------------

Panther Lake's display IP is version 30.02 (Xe3-LPD). Intel's upstream
display enablement adds 30.02 as a distinct display version and reuses some
Xe2-LPD base definitions only where explicitly reviewed. It still has
version-specific differences that must not be skipped:

* Display-version 30.02 has its own display workarounds.
* DMC firmware selection is extended for 30.02.
* Display bandwidth parameters are different from the earlier 30.00 profile.
* The maximum CDCLK is lower for 30.02 than for 30.00.

These are concrete examples of why simply routing Xe3 through the Haiku
Tiger Lake/Gen12 setup is unsafe. The Linux display patches provide a useful
porting map, but each register sequence and numeric parameter still needs
Intel PRM/Bspec confirmation and a Haiku-specific test.

Remaining implementation work
-----------------------------

1. Port and review the Xe3 display version 30.02 register definitions and
   initialization sequence from Intel's Xe3 display programming reference.
2. Add Xe3-specific display version, fuse, pipe/transcoder/plane, DBUF,
   CDCLK, power-well, interrupt, AUX/PHY, and DMC handling. Do not infer these
   from Tiger Lake or Alder Lake register layouts.
3. Implement validated linear scanout for the CPU-only 2D policy, with
   generation-specific stride, alignment, fetch extent, cacheability and
   flush requirements. Keep GPU command submission disabled.
4. Add Xe3-specific cursor and backlight support only after the matching
   display PRM requirements are implemented and tested.
5. Add pure validation tests, compile the Haiku driver/accelerant, and qualify
   Panther Lake and Wildcat Lake hardware. Until then these devices must remain
   unavailable to the accelerant.

Xe3P is not included here. Nova Lake Xe3P is a separate architecture/IP
enablement and needs its own PCI IDs and programming-reference review.

References
----------

* Intel Xe KMD supported GPUs:
  https://dgpu-docs.intel.com/overview/supported-hardware/xe-driver-gpus.html
* Intel Core Processor Series 3 (Wildcat Lake) Datasheet, Volume 1, Table 7:
  https://www.mouser.com/catalog/specsheets/Intel_913965_001.pdf
* Intel Xe3 Panther Lake initial enablement patch, including the initial
  display-disabled boundary and Bspec reference 72574:
  https://lore-kernel.gnuweeb.org/intel-xe/172835257320.1201327.15646848264368142051%402413ebb6fbb6/T/
* Intel Wildcat Lake Xe driver PCI-ID patch, Bspec reference 73951:
  https://lore-kernel.gnuweeb.org/intel-xe/174965803437.68523.13918478458699145867%401538d3639d33/T/
* Intel display enablement pull request summary for Panther Lake Xe3 LPD:
  https://lore-kernel.gnuweeb.org/intel-xe/87h68ni0wd.fsf%40intel.com/
* Intel display-version 30.02 patch (workaround/display IP registration):
  https://lore-kernel.gnuweeb.org/intel-gfx/20250613102256.3508267-2-dnyaneshwar.bhadane%40intel.com/
* Intel DMC firmware path update for display 30.02:
  https://lore-kernel.gnuweeb.org/intel-gfx/20250612203448.2948795-8-dnyaneshwar.bhadane%40intel.com/
