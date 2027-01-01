#!/usr/bin/env python3
"""Build a reproducible, source-pinned PSP firmware payload (no firmware in Git)."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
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
GIT_BLOB_RE = re.compile(r"^[0-9a-f]{40}$")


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


def _require_safe_directory(path: Path) -> None:
    info = path.lstat()
    if not stat.S_ISDIR(info.st_mode) or info.st_mode & 0o022:
        raise ValueError(f"unsafe package directory: {path}")


def _require_safe_regular_file(path: Path) -> None:
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
        raise ValueError(f"package file must be a single-link regular file: {path}")
    if info.st_mode & 0o022:
        raise ValueError(f"unsafe package file permissions: {path}")


def build_package(source: Path, output: Path) -> dict:
    lock = make_lock(source)
    if output.exists() or output.is_symlink():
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
    if package.is_symlink() or not package.is_dir():
        raise ValueError("package root must be a real directory")
    _require_safe_directory(package)
    lock_path = package / "firmware-lock.json"
    _require_safe_regular_file(lock_path)
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    if (lock.get("schema") != 1
            or lock.get("upstream_commit") != SOURCE_COMMIT
            or lock.get("upstream_repository") != "https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git"):
        raise ValueError("unsupported or unpinned firmware lock")
    if (lock.get("license") != "LICENSE.amdgpu"
            or lock.get("provenance") != "WHENCE"
            or lock.get("license_source_path") not in ("LICENSES/LICENSE.amdgpu", "LICENSE.amdgpu")):
        raise ValueError("firmware lock is missing required license/provenance metadata")
    entries = lock.get("files")
    if not isinstance(entries, list) or {e.get("source_path") for e in entries} != set(FILES) or len(entries) != len(FILES):
        raise ValueError("firmware lock inventory does not match the fixed allowlist")
    for entry in entries:
        if entry.get("installed_path") != entry.get("source_path"):
            raise ValueError("installed firmware path differs from the fixed source path")
        if not isinstance(entry.get("git_blob"), str) or not GIT_BLOB_RE.fullmatch(entry["git_blob"]):
            raise ValueError("invalid upstream Git blob object ID")
        if not isinstance(entry.get("size"), int) or not 0 < entry["size"] <= MAX_FILE_SIZE:
            raise ValueError("invalid firmware size in lock")
        if not isinstance(entry.get("sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]):
            raise ValueError("invalid SHA-256 in lock")

    amd_dir = package / "boot/system/data/firmware/amdgpu"
    for directory in (package / "boot", package / "boot/system",
                      package / "boot/system/data", package / "boot/system/data/firmware",
                      amd_dir, package / "documentation"):
        _require_safe_directory(directory)
    expected_names = {Path(path).name for path in FILES}
    actual_names = {p.name for p in amd_dir.iterdir()}
    if actual_names != expected_names:
        raise ValueError("installed firmware directory contains missing or unlisted entries")
    for entry in entries:
        path = amd_dir / Path(entry["installed_path"]).name
        _require_safe_regular_file(path)
        data = path.read_bytes()
        if len(data) != entry["size"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
            raise ValueError(f"firmware digest/size mismatch: {path.name}")
    docs = package / "documentation"
    if {p.name for p in docs.iterdir()} != {"LICENSE.amdgpu", "WHENCE"}:
        raise ValueError("documentation directory contains missing or unlisted entries")
    for required in ("LICENSE.amdgpu", "WHENCE"):
        _require_safe_regular_file(docs / required)
    return lock


def verify_installed_tree(boot_root: Path, lock_path: Path,
        expected_uid: int = 0) -> dict:
    """Verify the live /boot installation against the build-time lock."""
    lock_info = lock_path.lstat()
    if not stat.S_ISREG(lock_info.st_mode) or lock_info.st_nlink != 1:
        raise ValueError("installed firmware lock must be a single-link regular file")
    lock = json.loads(lock_path.read_text(encoding="utf-8"))
    if (lock.get("schema") != 1
            or lock.get("upstream_commit") != SOURCE_COMMIT
            or lock.get("upstream_repository") != "https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git"):
        raise ValueError("unsupported or unpinned installed firmware lock")
    if (lock.get("license") != "LICENSE.amdgpu"
            or lock.get("provenance") != "WHENCE"
            or lock.get("license_source_path") not in ("LICENSES/LICENSE.amdgpu", "LICENSE.amdgpu")):
        raise ValueError("installed firmware lock is missing required license/provenance metadata")
    entries = lock.get("files")
    if not isinstance(entries, list) or {e.get("source_path") for e in entries} != set(FILES) or len(entries) != len(FILES):
        raise ValueError("installed firmware lock inventory does not match allowlist")

    current = boot_root
    for component in ("system", "data", "firmware", "amdgpu"):
        info = current.lstat()
        if not stat.S_ISDIR(info.st_mode) or info.st_uid != expected_uid or info.st_mode & 0o022:
            raise ValueError(f"untrusted installed firmware directory: {current}")
        current = current / component
        info = current.lstat()
        if not stat.S_ISDIR(info.st_mode) or info.st_uid != expected_uid or info.st_mode & 0o022:
            raise ValueError(f"untrusted installed firmware directory: {current}")

    expected_names = {Path(path).name for path in FILES}
    if {p.name for p in current.iterdir()} != expected_names:
        raise ValueError("installed firmware directory has missing or unlisted files")
    for entry in entries:
        if entry.get("installed_path") != entry.get("source_path"):
            raise ValueError("installed path does not match the fixed firmware allowlist")
        if not isinstance(entry.get("size"), int) or not 0 < entry["size"] <= MAX_FILE_SIZE:
            raise ValueError("invalid installed firmware size in lock")
        if not isinstance(entry.get("sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]):
            raise ValueError("invalid installed firmware SHA-256 in lock")
        if not isinstance(entry.get("git_blob"), str) or not GIT_BLOB_RE.fullmatch(entry["git_blob"]):
            raise ValueError("invalid installed firmware Git blob ID in lock")
        path = current / Path(entry["installed_path"]).name
        info = path.lstat()
        if (not stat.S_ISREG(info.st_mode) or info.st_nlink != 1
                or info.st_uid != expected_uid or info.st_mode & 0o022):
            raise ValueError(f"unsafe installed firmware file: {path.name}")
        data = path.read_bytes()
        if len(data) != entry["size"] or hashlib.sha256(data).hexdigest() != entry["sha256"]:
            raise ValueError(f"installed firmware digest/size mismatch: {path.name}")
    return lock


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path,
        help="linux-firmware Git checkout with HEAD at the pinned commit")
    parser.add_argument("--output", type=Path,
        help="new package staging directory; must not already exist")
    parser.add_argument("--verify-installed-root", type=Path,
        help="verify the installed firmware below this /boot directory")
    parser.add_argument("--lock", type=Path,
        help="firmware-lock.json generated by the package build")
    args = parser.parse_args()

    if args.verify_installed_root is not None:
        if args.source is not None or args.output is not None or args.lock is None:
            parser.error("--verify-installed-root requires --lock and cannot be combined with --source/--output")
        lock = verify_installed_tree(args.verify_installed_root, args.lock)
        print(json.dumps({"verified": True, "upstream_commit": lock["upstream_commit"]}, indent=2))
        return 0

    if args.source is None or args.output is None or args.lock is not None:
        parser.error("package creation requires --source and --output only")
    lock = build_package(args.source.resolve(), args.output.resolve())
    print(json.dumps(lock, indent=2))
    return 0
