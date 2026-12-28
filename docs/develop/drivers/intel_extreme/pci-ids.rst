Intel Extreme PCI ID coverage and provenance
===============================================

Scope
-----

The kernel driver's `kSupportedDevices` table is a device-identification
allowlist for the Intel Extreme driver. This table covers the supported Intel
integrated graphics families from Gen2 through Gen11, including the Gen10
Cannon Lake family. Gen12 entries already present in the driver are retained
but are outside the scope of this update.

PCI ID source hierarchy
-----------------------

* Intel Graphics for Linux Programmer's Reference Manuals (PRMs) and platform
  datasheets are the primary authority for register layouts, display-engine
  behavior, command interfaces, memory interfaces, and generation-specific
  programming requirements:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html
* The upstream Linux DRM/i915 PCI ID definitions are used as the practical
  cross-check for PCI device identifiers and their platform grouping:
  `include/drm/intel/pciids.h` and `drivers/gpu/drm/i915/i915_pci.c`:
  https://github.com/torvalds/linux/tree/master/drivers/gpu/drm/i915
* Freedesktop's Xorg `modesetting` driver is a generic KMS client. It supports
  hardware for which a kernel KMS driver exists; it does not maintain an Intel
  PCI-ID table and is therefore a reference for the KMS boundary and display
  handoff model, not for enumerating Intel devices:
  https://manpages.debian.org/unstable/xserver-xorg-core/modesetting.4.en.html
* The Freedesktop Linux DRM documentation describes the i915 display/KMS
  implementation and its separation between device identification, display
  programming, and rendering:
  https://dri.freedesktop.org/docs/drm/gpu/i915.html

PCI IDs versus functional support
---------------------------------

A PCI ID match means only that the driver recognizes the device and assigns
it a generation/platform descriptor. It does not prove that every display
output, EDID path, panel backlight, interrupt, power sequence, cursor,
blitter, or rendering feature is implemented or validated on that device.

PRMs are used to validate hardware programming. PCI-ID lists are taken from
the upstream i915 device tables because PRMs are not a single consolidated
public registry of every marketed PCI device ID. Explicitly reserved and
simulation/SDV-only identifiers in the upstream tables are not added as
production devices.

Generation classification
-------------------------

Cannon Lake is classified separately as Gen10. Ice Lake, Elkhart Lake, and
Jasper Lake are classified as Gen11. This avoids treating Gen10/Gen11 devices
as generic Gen9 devices merely because they share the broad Intel Lake family
encoding.

The generic Xorg modesetting driver must not be confused with the Haiku
accelerant or the kernel Intel Extreme driver. On Linux, modesetting consumes
the KMS interface supplied by i915; it does not replace i915's hardware
initialization or PCI matching.

Validation status
-----------------

The PCI table is checked for duplicate device IDs and compared against the
production PCI IDs in the current upstream i915 PCI-ID header for the Gen2
through Gen11 platforms. Reserved and SDV-only IDs are intentionally excluded.
A successful PCI match is not a substitute for boot testing on each platform
or for PRM-based validation of the register paths used by the driver.
