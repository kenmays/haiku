#!/usr/bin/env python3
"""Build a reproducible, source-pinned PSP firmware payload (no firmware in Git)."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

SOURCE_COMMIT = "cc116cc451f80e2e86847a67bcf0a8a26a96b4c0"
FILES = (
    "amdgpu/psp_14_0_2_sos.bin",
    "amdgpu/psp_14_0_2_ta.bin",
    "amdgpu/psp_14_0_3_sos.bin",
    "amdgpu/psp_14_0_3_ta.bin",
)
MAX_FILE_SIZE = 32 * 1024 * 1024


def git(source: Path, *args: str) -> bytes:
    return subprocess.check_output(["git", "-C", str(source), *args])


def pinned_blob(source: Path, path: str) -> tuple[bytes, str]:
    data = git(source, "show", f"{SOURCE_COMMIT}:{path}")
    blob = git(source, "rev-parse", f"{SOURCE_COMMIT}:{path}").decode().strip()
    return data, blob


def find_license_path(source: Path) -> str:
    for candidate in ("LICENSES/LICENSE.amdgpu", "LICENSE.amdgpu"):
        result = subprocess.run(
            ["git", "-C", str(source), "cat-file", "-e", f"{SOURCE_COMMIT}:{candidate}"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if result.returncode == 0:
            return candidate
    raise ValueError("pinned source has no LICENSE.amdgpu file")


def make_lock(source: Path) -> dict:
    head = git(source, "rev-parse", "HEAD").decode().strip()
    if head != SOURCE_COMMIT:
        raise ValueError(f"linux-firmware checkout HEAD must be {SOURCE_COMMIT}, got {head}")
    entries = []
    for path in FILES:
        data, blob = pinned_blob(source, path)
        if not data or len(data) > MAX_FILE_SIZE:
            raise ValueError(f"invalid firmware size for {path}: {len(data)}")
        entries.append({
            "source_path": path,
            "installed_path": path,
            "git_blob": blob,
            "size": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        })
    license_path = find_license_path(source)
    license_text = git(source, "show", f"{SOURCE_COMMIT}:{license_path}")
    whence = git(source, "show", f"{SOURCE_COMMIT}:WHENCE")
    if not license_text.strip() or not whence.strip():
        raise ValueError("pinned LICENSE.amdgpu or WHENCE is missing")
    return {
        "schema": 1,
        "upstream_repository": "https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git",
        "upstream_commit": SOURCE_COMMIT,
        "files": entries,
        "license": "LICENSE.amdgpu",
        "license_source_path": license_path,
        "provenance": "WHENCE",
    }


def build_package(source: Path, output: Path) -> dict:
    lock = make_lock(source)
    if output.exists():
        raise FileExistsError(f"refusing to overwrite existing output: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = Path(tempfile.mkdtemp(prefix=".psp-package-", dir=output.parent))
    try:
        firmware_root = temp / "boot/system/data/firmware"
        amd_dir = firmware_root / "amdgpu"
        docs = temp / "documentation"
        amd_dir.mkdir(parents=True)
        docs.mkdir()
        for entry in lock["files"]:
            data, blob = pinned_blob(source, entry["source_path"])
            if blob != entry["git_blob"] or len(data) != entry["size"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
                raise ValueError(f"source changed while packaging: {entry['source_path']}")
            target = amd_dir / Path(entry["installed_path"]).name
            target.write_bytes(data)
            target.chmod(0o644)
        (docs / "LICENSE.amdgpu").write_bytes(git(source, "show", f"{SOURCE_COMMIT}:{lock['license_source_path']}"))
        (docs / "WHENCE").write_bytes(git(source, "show", f"{SOURCE_COMMIT}:WHENCE"))
        (temp / "firmware-lock.json").write_text(json.dumps(lock, indent=2) + "\n", encoding="utf-8")
        for directory, _, _ in os.walk(temp):
            Path(directory).chmod(0o755)
        verify_package(temp)
        os.replace(temp, output)
        return lock
    except Exception:
        shutil.rmtree(temp, ignore_errors=True)
        raise


def verify_package(package: Path) -> dict:
    lock = json.loads((package / "firmware-lock.json").read_text(encoding="utf-8"))
    if lock.get("schema") != 1 or lock.get("upstream_commit") != SOURCE_COMMIT:
        raise ValueError("unsupported or unpinned firmware lock")
    entries = lock.get("files")
    if not isinstance(entries, list) or {e.get("source_path") for e in entries} != set(FILES) or len(entries) != len(FILES):
        raise ValueError("firmware lock inventory does not match the fixed allowlist")
    amd_dir = package / "boot/system/data/firmware/amdgpu"
    expected_names = {Path(path).name for path in FILES}
    actual_names = {p.name for p in amd_dir.iterdir()}
    if actual_names != expected_names:
        raise ValueError("installed firmware directory contains missing or unlisted entries")
    for entry in entries:
        path = amd_dir / Path(entry["installed_path"]).name
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"firmware is not a regular file: {path.name}")
        data = path.read_bytes()
        if len(data) != entry.get("size") or hashlib.sha256(data).hexdigest() != entry.get("sha256"):
            raise ValueError(f"firmware digest/size mismatch: {path.name}")
        if path.stat().st_mode & 0o022:
            raise ValueError(f"unsafe firmware permissions: {path.name}")
    for required in ("LICENSE.amdgpu", "WHENCE"):
        if not (package / "documentation" / required).is_file():
            raise ValueError(f"missing required provenance file: {required}")
    return lock


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True,
        help="linux-firmware Git checkout with HEAD at the pinned commit")
    parser.add_argument("--output", type=Path, required=True,
        help="new package staging directory; must not already exist")
    args = parser.parse_args()
    lock = build_package(args.source.resolve(), args.output.resolve())
    print(json.dumps(lock, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
