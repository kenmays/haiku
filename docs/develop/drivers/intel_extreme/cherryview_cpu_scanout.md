Cherryview (CHV) CPU-only 2D scanout qualification
=================================================

Status
------

Cherryview (Braswell, Gen8 graphics) is identified by
`INTEL_GROUP_CHV` and is deliberately not admitted to the CPU-only 2D
framebuffer path. It must not be routed through the Broadwell Gen8 primary
plane validator merely because `DeviceType::Generation()` returns 8.

This review resolves the ambiguity in the Cherryview global-GTT PTE writer
and adds source-level regression coverage. It does **not** enable Cherryview
CPU raster. A complete Cherryview display-plane programming reference and
hardware qualification are still required.

Authoritative Intel material
----------------------------

The public Intel Open Source HD Graphics PRM for Cherry Trail/Braswell,
Volume 2e, October 2015, revision 1.1, document reference
`IHD-OS-CHV-BSW-Vol 2e-10.15`, documents the Cherryview memory map and GTT
entry format in its "GTT Table Format Change" section (printed pages 4-5):

* GTT entries are 32-bit.
* Physical address bits 38:32 are encoded in PTE bits 10:4.
* Bit 3 is Graphics Data Type (GFDT).
* Bits 2:1 are coherency control for the GT non-caching-agent case.
* Bit 0 is the valid bit.
* The PRM explains that the coherency field applies to graphics-initiated
  accesses; host/CPU-initiated IOSF cycles are already coherent and the
  aperture translation path can ignore that field.

The PRM also documents GTT stolen memory, the GTTMMADR layout, and the
separation between the CPU-visible aperture and graphics translation
structures. Direct CPU access to GTT stolen memory is prohibited.

Implementation change
---------------------

`intel_encode_chv_gtt_pte_non_snooped()` now expresses the documented CHV
32-bit PTE format explicitly. It validates page alignment and the 39-bit
physical-address limit, places address bits 38:32 in bits 10:4, leaves GFDT
and coherency fields clear, and sets the valid bit.

`set_gtt_entry()` dispatches CHV through this helper instead of relying on
the generic Gen8+ expression. The encoded PTE value is unchanged for the
non-snooped policy previously emitted by the generic path; the change makes
the policy explicit and prevents future accidental conflation with
Broadwell's cache policy.

The coherency-field choice here describes the CPU aperture translation
semantics documented by Intel. It does not prove that display-engine fetches
from every CHV plane configuration are coherent with CPU writes. The
accelerant continues to require an independently qualified scanout path.

Regression coverage
-------------------

`IntelLegacyGttPteTest` now checks:

* 39-bit physical address extension into PTE bits 10:4;
* reserved GFDT and coherency fields remain clear for this policy;
* highest page-aligned 39-bit address;
* rejection of unaligned and out-of-range addresses;
* rejection of a null output pointer.

These tests are source changes only; they have not been compiled or executed
in this environment.

Display-engine findings and remaining blockers
----------------------------------------------

The public CHV Volume 2e reference found in this review is a GT/memory and
command-reference volume; it is not a complete display-engine programming
manual. The following distinctions are corroborated by maintained Linux
i915 code and historical Intel-gfx integration patches, but are not treated
as substitutes for Intel's platform-specific display BSpec/PRM:

* Cherryview's display block is VLV-derived, with the additional Pipe C.
* Cherryview uses the VLV primary-plane format set and VLV minimum-CDCLK and
  alignment policy.
* The primary plane uses the i965-style plane programming functions because
  Cherryview is display version 8, but it has platform-specific behavior
  (including Pipe B reflection and Pipe C/PSR differences).
* Cherryview's three-pipe topology cannot be represented by the current
  ValleyView two-pipe invocation of the legacy scanout validator.
* The driver maps the south display register blocks at the ValleyView
  display-base offset for both VLV and CHV. This does not, by itself, prove
  the full primary-plane layout or safe programming sequence.

Before CPU raster can be enabled, obtain or verify the Cherryview display
register programming reference for:

1. Primary-plane control, surface/base, stride, linear offset, size and
   position fields for pipes A, B and C.
2. Supported primary-plane pixel formats and the exact format encodings.
3. Linear/tiled selection, rotation/reflection restrictions, and required
   surface alignment.
4. Which planes and pipes can be active simultaneously, and how each
   primary plane maps to its pipe.
5. Required display power-well and clock state while reading plane registers.
6. GGTT/display-fetch coherency and ordering for CPU writes through the
   aperture, including the required posting/flush operation.
7. VT-d/IOMMU and GGTT update/unbind ordering for Cherryview.

The present engine gate admits ValleyView explicitly but does not include
`INTEL_GROUP_CHV`; the Broadwell-only Gen8 branch also excludes it. Keep that
fail-closed behavior until a Cherryview-specific validator is implemented
and tested. Do not broaden the existing VLV validator to three pipes by
assumption.

References
----------

* Intel, *Intel Open Source HD Graphics PRM, Cherry Trail/Braswell,
  Volume 2e: Additional Command Reference Information*, October 2015,
  Rev. 1.1, IHD-OS-CHV-BSW-Vol 2e-10.15, especially pp. 4-5 (GTT entry
  format), and pp. 6-8 (stolen memory and GTTMMADR).
  https://kiwitree.net/~lina/intel-gfx-docs/prm/chv/intel-gfx-bspec-osrc-chv-bsw-vol2e-commandreference-additionalinformation.pdf

* Linux i915 `i9xx_plane.c`: Cherryview selects the VLV primary format set,
  i965 plane functions, VLV minimum-CDCLK and alignment handling, and
  platform-specific Pipe B rotation behavior.
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/display/i9xx_plane.c

* Linux i915 `intel_gtt.c`: Cherryview-specific PPAT/snoop handling and
  comments describing which GGTT accesses do not snoop.
  https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/i915/gt/intel_gtt.c

* Intel-gfx Cherryview bring-up discussion: display block based on ValleyView
  with Pipe C added. This is historical implementation corroboration, not
  the normative register authority.
  https://www.mail-archive.com/intel-gfx%40lists.freedesktop.org/msg36537.html
