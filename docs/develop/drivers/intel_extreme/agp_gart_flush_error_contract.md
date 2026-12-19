AGP/GART flush error contract for future Gen8+ support
=====================================================

Status
------

Design/audit document only. This change does not alter the public module
interface or enable any new hardware generation.

Current interface
-----------------

`headers/private/graphics/AGP.h` declares the provider callback as:

```c
void (*flush_tlbs)(void* aperture);
```

The generic GART manager calls it after successful bind/unbind batches and
after rollback. Because it returns void, the manager cannot distinguish a
completed invalidation from a timeout, unavailable GT, power-state failure,
or a rejected request. A provider therefore cannot honestly promise that
successful `BindMemory()` means the newly installed mapping is visible to
all relevant translation clients.

Failure-path observations
-------------------------

1. `Aperture::BindMemory()` rolls back pages already bound when a later page
   bind fails, then calls the void flush callback. It returns the original
   bind error even if rollback invalidation cannot be completed.
2. The get-memory-map failure path has the same rollback/void-flush issue.
3. `Aperture::UnbindMemory()` returns immediately if an individual
   `unbind_page()` fails. Earlier pages in that same batch may already have
   had their PTEs changed, but the manager does not attempt a final flush on
   that error path. The bound flag remains set, which is conservative for
   ownership bookkeeping, but it does not make the partially modified PTE
   range atomic.
4. Successful unbind clears the bound flag before invoking the void flush.
   The API cannot report that the translations may still be cached if
   invalidation fails.
5. Intel's current provider has no Gen8+ invalidation implementation; the
   Gen8+ guard prevents this callback from being used for unsupported
   hardware.

These observations mean the current callback contract is insufficient for
a future provider that must report invalidation completion as part of the
mapping operation.

Recommended compatible evolution
--------------------------------

Do not silently change the existing `agp_gart_bus_module_info` layout while
retaining the `busses/agp_gart/.../v0` module name. A kernel and bus module
built from different interface revisions could interpret the function
pointer layout or return convention incorrectly.

Preferred approach:

* Introduce an explicitly versioned v1 provider interface/module name.
* Make the v1 `flush_tlbs` callback return `status_t`.
* Keep v0 support for existing providers and legacy hardware while the
  generic manager negotiates v1 first and falls back to v0 only for
  providers whose documented semantics are adequate.
* Do not use v0 fallback for Gen8+; a provider that cannot report completion
  must fail closed for that hardware.
* Ensure provider initialization and teardown cannot leave a v1 callback
  pointer dangling or allow concurrent aperture destruction during a flush.

Required generic-manager semantics for v1
-----------------------------------------

* Bind: install all PTEs, request the required visibility operation and
  invalidation, wait for its documented completion, then set
  `BIND_APERTURE` and return success.
* Bind failure: roll back every successfully installed page, attempt the
  required visibility/invalidation operation, and preserve both the original
  bind error and rollback/flush failure in diagnostics. If rollback or
  invalidation fails, retain conservative bound/poisoned state so memory
  cannot be freed or reused as though the aperture were clean.
* Unbind: attempt all page unbinds even if one fails, remember the first
  error, then perform the required visibility/invalidation operation for
  every PTE that may have changed. Clear `BIND_APERTURE` only when both
  unbinding and invalidation are confirmed successful.
* Flush timeout/failure: leave ownership state conservative, prevent reuse
  of the affected aperture range, and surface a status to the caller.
* A flush must define which domains it covers. GGTT alias write visibility,
  GGTT translation-cache invalidation, engine TLB invalidation, and VT-d
  IOTLB/context invalidation are not interchangeable.

Open design questions
---------------------

* Whether v1 should provide a separate `sync_updates` and
  `invalidate_translations` callback, or one combined synchronous
  `flush_tlbs` callback with a documented full contract.
* Whether a provider needs a begin/end batch API to prevent partial
  publication of PTE updates.
* How to represent a poisoned aperture range so later cleanup can retry
  safely without losing the original error.
* Whether a per-device invalidation may sleep and what lock ordering is
  valid in the AGP manager.
* Which GT/engine/GuC clients must be invalidated on each platform and how
  the completion condition is verified from the corresponding Intel PRM.

Evidence boundary
-----------------

The current Linux i915 implementation corroborates that GGTT invalidation
has generation- and capability-dependent paths, including GuC CT, Gen12
GUC_TLB_INV_CR, and Gen8 GTCR paths. This is useful implementation evidence
but does not define Haiku's API or replace Intel PRM/BSpec completion rules.

References:

* Haiku AGP/GART callback declaration:
  `headers/private/graphics/AGP.h`.
* Haiku generic bind/unbind/rollback paths:
  `src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp`.
* Linux i915 GGTT invalidation implementation:
  https://kernel.googlesource.com/pub/scm/linux/kernel/git/torvalds/linux/+/8a0224da5f808694b1fd0d00e26f0c8dcad179b5/drivers/gpu/drm/i915/gt/intel_ggtt.c

Provider and loader migration audit
-----------------------------------

The complete branch tree contains one production provider in
`src/add-ons/kernel/busses/agp_gart/intel_gart.cpp`. It registers only
`busses/agp_gart/intel/v0`. The generic manager enumerates the
`busses/agp_gart` module list and currently casts every successfully loaded
provider to the v0 structure. A v1 provider cannot simply be added without
teaching the manager to identify and validate the version before accessing
version-specific members.

The provider's current flush routine is also not a valid v1 implementation
merely by changing its return type. It reads the final GTT entry, orders
writes with `sfence`, and either writes the legacy flush page or executes
`wbinvd`. It has no status-returning hardware completion poll, timeout,
power-domain validation, or generation-specific Gen8+/Gen12 invalidation.
Returning `B_OK` from a wrapper around this routine would falsely convert
an unverified operation into a success contract.

The existing `gart_tester.cpp` registers a synthetic v0 provider. It tests
partial-bind rollback and retryable teardown by injecting bind, physical-map,
and unbind failures, but its flush callback is void and cannot inject or
assert flush failure. The test therefore does not cover the central new v1
contract.

Migration constraints
----------------------

* Keep `busses/agp_gart/intel/v0` and the v0 structure unchanged for now.
* Add version-aware discovery before introducing any v1 provider. The
  manager must inspect the loaded module's advertised name/version while it
  still has only a `module_info*`, then cast to the matching structure.
* Do not reinterpret an unknown future version as v0. Release the module
  reference and continue discovery or return a clear unsupported status.
* Keep the Intel provider on v0 until its actual platform-specific
  invalidation routine can return a verified completion status. A v1
  callback must not be a cosmetic signature change.
* Extend the GART test provider with a v1 implementation and injected flush
  failures before relying on the new manager state transitions.
* Add tests for partial unbind followed by flush, rollback flush failure,
  successful bind only after flush completion, and retained backing memory
  after invalidation failure.
* Review the provider/module loader's locking and module reference lifetime
  when implementing version dispatch. The current manager keeps the loaded
  module reference in the aperture object and releases it in the destructor;
  that lifetime rule must remain true for either interface version.

No provider or manager code is changed by this audit update. The safe next
implementation step is the manager-side version-dispatch and state-machine
change, accompanied by v1 fault-injection tests; hardware-specific Intel v1
registration remains blocked until its flush completion semantics are proven.

Intel documentation cross-check
-------------------------------

The Intel documentation confirms that GTT update and translation visibility
are platform-defined contracts, not generic properties that can be inferred
from the callback name:

* Haswell Graphics PRM, Memory Views, "Graphics Translation Tables" and
  "GTTADR": the global GTT is updated through the GTTADR alias; the documented
  entry format is one DWord per 4 KB page for that platform. This is not a
  Gen8+ PTE format.
* 8th Generation Intel Core Processor Family S-platform Datasheet, Volume 2,
  section 4.10: the documented GTTMMADR allocation is 16 MB, with GTTADR at
  GTTMMADR + 8 MB. The document requires PTE writes through the alias and
  states that the device snoops those writes to invalidate cached
  translations. This establishes the alias and snooping behavior for the
  specified platform family; it does not prove a universal Gen8+ register
  layout or define a software-visible timeout/status result.
* 10th Generation Intel Processor Datasheet, Volume 2, section 4.1.12:
  likewise documents an alias for PTE writes and device snooping for cached
  translation invalidation. It is corroborating platform documentation, not
  a substitute for the Tiger Lake or Alder Lake PRMs.

The datasheets' statement that the device snoops GTTADR writes must not be
overstated as a provider-level success guarantee. The documentation cited
here does not define a status register/polling protocol by which Haiku can
prove that all relevant translation clients have completed invalidation,
nor does it define how a timed-out or power-gated client should be reported.
That missing completion/error contract is why the manager's v0 callback
cannot safely be promoted to a synchronous v1 contract by signature alone.

Official reference index:

* Intel Graphics for Linux Programmer's Reference Manuals landing page:
  https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/overview.html
* Haswell Graphics PRM, Memory Views:
  https://cdrdv2-public.intel.com/690966/intel-gfx-prm-osrc-hsw-memory-views.pdf
* 8th Generation Intel Core Processor Family S-platform Datasheet, Volume 2:
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/8th-gen-processor-family-s-platform-datasheet-vol-2.pdf
* 10th Generation Intel Processor Datasheet, Volume 2:
  https://www.intel.com/content/dam/www/public/us/en/documents/datasheets/10th-gen-core-families-datasheet-vol-2-datasheet.pdf
