# AMDGPU PSP 14.x firmware package manifest (staging specification)

Status: **source snapshot pinned; binary package not yet releasable**.

This document defines the narrowly scoped firmware payload consumed by
`haiku_psp_firmware_provider.cpp`. It deliberately does not add firmware
binaries to the Haiku source repository.

## Source provenance

- Upstream project: `kernel-firmware/linux-firmware`
- Immutable source commit: `cc116cc451f80e2e86847a67bcf0a8a26a96b4c0`
- Source browser:
  `https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware/+/cc116cc451f80e2e86847a67bcf0a8a26a96b4c0/`
- Manifest: `WHENCE` at the same commit; AMDGPU section lists all four
  standard files below and declares them redistributable under
  `LICENSE.amdgpu`.
- License source: `LICENSE.amdgpu` from that exact source commit. The
  package must include the complete, unmodified license text, not a summary.
- The selected snapshot also contains `amdgpu/dcn_4_0_1_dmcub.bin`, but this
  package intentionally excludes it: the current provider only selects PSP
  SOS/TA images. DMCUB must be handled by a separate, reviewed DCN firmware
  package manifest when the runtime loader is ready for it.

The pinned snapshot is selected as a reproducible source baseline, not as
proof that these four images are correct for every Navi48 board. A later
upstream firmware update must be adopted by changing this commit and
re-reviewing the manifest.

## Payload allowlist

Only the standard (non-kicker) PSP firmware files are in scope:

| MP0 IP revision | Upstream relative path | Installed relative path |
|---|---|---|
| 14.0.2 | `amdgpu/psp_14_0_2_sos.bin` | `amdgpu/psp_14_0_2_sos.bin` |
| 14.0.2 | `amdgpu/psp_14_0_2_ta.bin` | `amdgpu/psp_14_0_2_ta.bin` |
| 14.0.3 | `amdgpu/psp_14_0_3_sos.bin` | `amdgpu/psp_14_0_3_sos.bin` |
| 14.0.3 | `amdgpu/psp_14_0_3_ta.bin` | `amdgpu/psp_14_0_3_ta.bin` |

Do not package any `*_kicker.bin`, other PSP revisions, unrelated AMDGPU
firmware, symlinks, or user-provided replacement files. The runtime selector
must continue to choose the pair using validated IP Discovery; package
presence must not influence the selected revision.

## Installation contract

Install under:

```
/boot/system/data/firmware/amdgpu/
```

Required ownership and mode:

- Directories: root:root, not group- or world-writable (suggested mode 0755).
- Firmware files: root:root, not group- or world-writable (suggested mode 0644).
- Regular files only; no symlinks or hard links supplied by the package.
- Preserve upstream binary bytes exactly. Do not patch, strip, wrap, rename,
  recompress in-place, or transform the firmware payloads.
- Install the complete `LICENSE.amdgpu` and a copy of the pinned `WHENCE`
  (or a package-local provenance extract that preserves the complete
  applicable AMDGPU stanza and its license reference) under the package's
  documentation directory.

The destination matches the current kernel provider's fixed directory walk
and root-ownership/non-writable checks. Package installation must be atomic:
stage into a temporary package-owned directory, verify all content, then
publish the complete directory. Never leave a partial SOS/TA pair after a
failed install or upgrade.

## Mandatory release metadata still to generate

The pinned source commit and WHENCE establish provenance and the filenames,
but the binary package is not releasable until the packaging build obtains
and records, for each of the four binary files:

1. Exact byte length.
2. SHA-256 digest computed from the downloaded bytes.
3. Upstream Git blob object ID from the pinned source tree.
4. Confirmation that the downloaded bytes match the blob at the pinned
   revision and the recorded SHA-256.

Do not copy digest values from a different firmware snapshot. Do not use a
mutable `main` URL as the package source. The four hashes and lengths are
intentionally not fabricated in this source-only manifest; generate them
from the actual pinned binary objects as part of the package build, review
them, then commit the completed lock data before publishing a package.

## Package verification tests

The package builder/installer must fail closed for each of these cases:

- Missing one file from either SOS/TA pair.
- Any byte-length or SHA-256 mismatch.
- A file that is empty, oversized, non-regular, or a symlink.
- A source object that does not match the pinned upstream commit.
- A package that contains kicker firmware or unlisted files.
- A target directory or file with unsafe ownership or write permissions.
- A failed install/upgrade that would leave only one half of a pair.

The installed tree must be re-opened and checked after installation. The
provider itself continues to enforce the path allowlist, ownership, file type,
permissions, bounded read, and exact read length at runtime; package-time
checks do not replace those checks.

## Hardware qualification gate

Do not equate MP0 firmware availability with Navi48 compatibility. Before
enabling a PSP boot transaction, record real-device evidence for each target
board: PCI/subsystem identity, validated IP Discovery MP0 version and
instance, selected SOS/TA filenames, container parser result, and successful
firmware acquisition/release. A PSP boot is a separate subsequent milestone
requiring a reviewed DMA/staging/mailbox/timeout/rollback design.

No PSP boot, bus-master enablement, GPU reset, or display modeset is authorized
by this manifest.


## Package builder and verification

A source-only builder now lives at
`src/add-ons/accelerants/amdgpu_rdna4/tools/package_psp_firmware.py`.
It requires a local `linux-firmware` Git checkout whose `HEAD` is exactly
the pinned commit. It obtains each blob with `git show`, records the Git blob
ID, byte length and SHA-256 in a generated `firmware-lock.json`, copies the
complete license and WHENCE, stages the exact four-file payload, verifies the
staged result, and publishes it with a same-filesystem rename. It refuses to
overwrite an existing output directory.

Example (after checking out the exact upstream commit):

```sh
git clone https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git
git -C linux-firmware checkout --detach cc116cc451f80e2e86847a67bcf0a8a26a96b4c0
python3 src/add-ons/accelerants/amdgpu_rdna4/tools/package_psp_firmware.py \
  --source linux-firmware --output /tmp/haiku-amdgpu-psp-package
```

The output is a staging tree containing
`boot/system/data/firmware/amdgpu/`, `documentation/LICENSE.amdgpu`,
`documentation/WHENCE`, and `firmware-lock.json`. It is not yet a Haiku
package-manager archive or an installed system tree. The generated lock
contains the actual measured digest values; no checksum values are
hand-entered or guessed.

After the package has been installed, verify the live firmware directory
against the generated lock (run with sufficient permission to inspect the
root-owned system tree):

```sh
python3 src/add-ons/accelerants/amdgpu_rdna4/tools/package_psp_firmware.py \\
  --verify-installed-root /boot \\
  --lock /path/to/firmware-lock.json
```

The installed-tree verifier checks every directory from `/boot` through
`system/data/firmware/amdgpu` for root ownership and safe write permissions,
requires the exact four-file allowlist, rejects symlinked boot roots, symlinked
or hard-linked lock files, symlinks and hard links in the firmware tree, and
recomputes each file's size and SHA-256. It also requires the pinned upstream
repository and the expected license/provenance fields in the lock, matching
the package-stage verifier. It does not install files or replace
the need for an atomic HaikuPorts package recipe.

The kernel provider also rechecks the opened firmware inode after reading:
regular-file type, device/inode identity, byte length, owner, link count and
mode must remain unchanged. This narrows the window for file replacement or
metadata changes during acquisition; it does not replace the trusted-directory
chain or the container parser.

The portable test suite now includes package-verifier tests for a valid
payload, missing pair member, digest mismatch, unlisted file, symlink
substitution and unsafe file permissions. Those tests are wired into the
RDNA4 GitHub Actions workflow. A workflow result is required before treating
the implementation as validated.
