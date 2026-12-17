Intel Extreme cursor and backlight unified patchset
=====================================================

Integration branch
------------------

work/intel-cursor-backlight-unified-20261217

Base branch: work/intel-extreme-clean-master-20261216
Base commit: fb4f426f85252141ae6550eb268bca75c90d9e97

This branch is based on the clean-master Intel driver work. It selectively
carries ValleyView cursor register-layout metadata and validation helpers
from work/haswell-0412-2d-foundation. It does not merge the two divergent
branch histories.

Included cursor work
-------------------

* Retains the Haswell hardware-cursor runtime in cursor.cpp:
  * pipe selection and single-active-pipe validation;
  * cursor surface allocation/aperture bounds checks;
  * 64/128/256 ARGB cursor modes and AND/INVERT shape conversion;
  * position/hotspot encoding and display clipping;
  * write-combining store fence before arming the cursor base register;
  * cursor retirement/restore checks and software fallback for unsupported
    platforms.
* Retains generation-specific legacy cursor capability and register metadata.
* Adds the ValleyView (Bay Trail) register-layout entry in
  intel_cursor_registers.h and pure validation/encoding helpers in
  valleyview_cursor.h.

Important runtime boundary
--------------------------

The ValleyView header is validation-only. cursor.cpp does not dispatch
ValleyView cursor operations to it. Non-Haswell cursor programming remains
disabled and must continue to fall back to the software cursor. The same
restriction applies to legacy cursor generations whose address, format,
retirement, and pipe-routing rules are not fully wired into a runtime path.
Register metadata must not be mistaken for enabled hardware support.

Included backlight work
----------------------

The clean-master base already contains shared PWM validation helpers and
accelerant backlight hooks. The hooks expose brightness only when internal
panel routing and VBT PWM metadata satisfy eligibility checks. The PWM
helper uses checked 64-bit arithmetic for period calculations. Existing
regression tests cover eligibility and period calculation cases.

Validation status
-----------------

This patchset has not been built or run on hardware as part of its integration.
Existing unit-test sources are present in the base branch, but their execution
is not claimed here.

Required follow-up before enabling additional cursor generations:

* connect each generation's cursor register layout to a runtime path;
* validate surface address type, alignment, aperture bounds, pixel format,
  stride/size, pipe routing, and required power/clock state;
* implement and verify disable/retirement completion before buffer reuse;
* retain software cursor fallback on any unsupported or failed operation;
* run accelerant unit tests and build the driver, then test physical hardware
  for each claimed generation.

The CPU-only 2D rendering policy is unchanged. GPU BLT/BCS acceleration is
not enabled by this patchset.
