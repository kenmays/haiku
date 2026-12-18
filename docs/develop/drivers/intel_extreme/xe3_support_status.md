Xe3 (Panther Lake and Wildcat Lake) support status
====================================================

Scope
-----

This change adds PCI identification and an explicit architecture boundary for
Intel Xe3 integrated graphics. It does not claim working display modesetting,
scanout, hardware cursor, backlight, or 2D acceleration.

Architecture identification
---------------------------

Xe3 is represented by distinct Panther Lake (`INTEL_GROUP_XE3`) and Wildcat
Lake (`INTEL_GROUP_XE3_WCL`) groups. Both report graphics generation 15, but
remain separately identifiable because their display IP differs. The current
Gen12 accelerant paths are not reused for Xe3.

Recognized Panther Lake PCI IDs:

* 8086:B080, B081, B082, B083
* 8086:B084, B085, B086, B087, B08F
* 8086:B090, B091, B092, B0A0, B0A1, B0A2, B0B0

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

The PCI device table currently enumerates these IDs and publishes device nodes, but opening an Xe3 node fails with `B_NOT_SUPPORTED` during `intel_extreme_init()`. This is identification-only enumeration: it does not create shared display state or expose an accelerant instance. Keep this distinction explicit in diagnostics and support claims until a separately validated display path is available.
Panther Lake uses Xe3 graphics and display IP version 30.00; Wildcat Lake uses
display IP version 30.02. Neither is compatible with the Tiger Lake display
version 12 programming model used by the current Haiku accelerant.

Linux's Xe driver and shared Intel display code are useful implementation
references, but are not evidence that Haiku's Gen12 register paths are valid
on Xe3. The initial Xe3 Xe-driver enablement explicitly disabled display until
the display patches landed. Later Linux display enablement is a separate
body of work, not a blanket guarantee that the existing Haiku accelerant is
compatible.

Display IP findings from Intel's Xe3 enablement
------------------------------------------------

Panther Lake uses display IP 30.00; Wildcat Lake uses display IP 30.02.
Intel's upstream display enablement adds 30.02 as a distinct display version
and reuses Xe2-LPD base definitions only where explicitly reviewed. It still
has version-specific differences that must not be skipped:

* Display-version 30.02 has its own display workarounds.
* DMC firmware selection is extended for 30.02.
* Display bandwidth parameters are different from the 30.00 profile.
* The maximum CDCLK is lower for 30.02 than for 30.00.

These are concrete examples of why simply routing Xe3 through the Haiku
Tiger Lake/Gen12 setup is unsafe. The Linux display patches provide a useful
porting map, but each register sequence and numeric parameter still needs
Intel PRM/Bspec confirmation and a Haiku-specific test.

Xe3 platform-specific display profile
--------------------------------------

The driver now distinguishes the two currently identified Xe3 display
profiles:

* Panther Lake: display IP 30.00.
* Wildcat Lake: display IP 30.02.

A pure validation header and test target capture the reviewed upstream
platform deltas without enabling hardware programming:

* Maximum CDCLK: 691.2 MHz for display 30.00 and 480 MHz for display 30.02
  (Intel Bspec 68861).
* Wildcat Lake display 30.02 system-agent bandwidth profile:
  deburst 32, programmable bandwidth limit 22 GB/s, 256 display RTIDs,
  derating 10 (Intel Bspec 68859).
* C10 PHY topology: Panther Lake uses C10 on port A; Wildcat Lake uses C10
  on ports A and B.
* Wildcat Lake has one scaler per pipe and does not support pipe joining
  (Intel Bspec 74286; upstream i915 fixes from October 2026). Modes requiring
  pipe joining must therefore be rejected rather than exposed as usable modes.
  Intel's April 2026 Series 3 datasheet lists 4K60 maximum DP/HDMI/eDP modes.
  In a December 2026 discussion of the upstream fix, Intel display engineering
  reiterated 4K@60 as the recommended hardware limit and warned that higher
  modes can underrun under some bandwidth/configuration conditions. A report
  that a particular joined-pipe mode can light up is not evidence that the
  configuration is validated or safe.

These validators are not yet connected to active mode-setting code. That is
intentional while Xe3 initialization remains disabled. The October 2026 upstream WCL corrections are important follow-up constraints:
initial 30.02 enablement alone was insufficient to describe the platform's
scaler and pipe-joiner topology. Haiku records these as pure validation rules
but does not yet have an active Xe3 modeset path. The upstream Wildcat Lake
enablement also extends the DMC load path for display 30.02 to use the
Xe3-LPD DMC firmware path; Haiku still needs a verified firmware loading and
version/size policy before display power management can be enabled.

Remaining implementation work
-----------------------------

1. Integrate the new Xe3 platform profile validators into a separately reviewed display-version dispatch layer.
2. Port and review the Xe3 display version 30.00/30.02 register definitions and
   initialization sequence from Intel's Xe3 display programming reference.
3. Add Xe3-specific display version, fuse, pipe/transcoder/plane, DBUF,
   CDCLK, power-well, interrupt, AUX/PHY, and DMC handling. Do not infer these
   from Tiger Lake or Alder Lake register layouts.
4. Implement validated linear scanout for the CPU-only 2D policy, with
   generation-specific stride, alignment, fetch extent, cacheability and
   flush requirements. Keep GPU command submission disabled.
5. Add Xe3-specific cursor and backlight support only after the matching
   display PRM requirements are implemented and tested.
6. Add/extend pure validation tests, compile the Haiku driver/accelerant, and qualify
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
  display-disabled boundary, PCI IDs B080/B081/B082/B090/B091/B092/B0A0/B0A1/B0A2,
  and Bspec reference 72574:
  https://lore-kernel.gnuweeb.org/intel-xe/172835257320.1201327.15646848264368142051%402413ebb6fbb6/T/
* Intel Wildcat Lake Xe driver PCI-ID patch, Bspec reference 73951:
  https://lore-kernel.gnuweeb.org/intel-xe/174965803437.68523.13918478458699145867%401538d3639d33/T/
* Intel display enablement pull request summary for Panther Lake Xe3 LPD:
  https://lore-kernel.gnuweeb.org/intel-xe/87h68ni0wd.fsf%40intel.com/
* Intel display-version 30.02 patch (workaround/display IP registration):
  https://lore-kernel.gnuweeb.org/intel-gfx/20250613102256.3508267-2-dnyaneshwar.bhadane%40intel.com/
* Intel DMC firmware path update for display 30.02:
  https://lore-kernel.gnuweeb.org/intel-gfx/20250612203448.2948795-8-dnyaneshwar.bhadane%40intel.com/
* Intel-authored WCL scaler and pipe-joiner corrections (Bspec 74286),
  October 2026:
  https://patch.msgid.link/20261028070404.1913843-2-vidya.srinivas@intel.com
  https://patch.msgid.link/20261028070404.1913843-3-vidya.srinivas@intel.com
* Intel Core Processor Series 3 (Wildcat Lake) Datasheet, Volume 1,
  display interface and maximum-resolution tables:
  https://www.mouser.com/pdfDocs/913965_0012.pdf
* Intel display-engineering clarification on WCL modes above 4K60 and
  bandwidth-underrun risk, December 2026:
  https://lore-kernel.gnuweeb.org/regressions/BL1PR11MB5383BC0D18F8C27C963D9D74F4502%40BL1PR11MB5383.namprd11.prod.outlook.com/T/
