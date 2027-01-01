import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

TOOL = Path(__file__).parents[1] / "tools" / "package_psp_firmware.py"
SPEC = importlib.util.spec_from_file_location("package_psp_firmware", TOOL)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class PackageVerificationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.package = self.root / "package"
        self.firmware = self.package / "boot/system/data/firmware/amdgpu"
        self.docs = self.package / "documentation"
        self.firmware.mkdir(parents=True)
        self.docs.mkdir()
        entries = []
        for index, name in enumerate(MODULE.FILES):
            payload = ("firmware:" + name).encode()
            target = self.firmware / Path(name).name
            target.write_bytes(payload)
            target.chmod(0o644)
            entries.append({
                "source_path": name,
                "installed_path": name,
                "git_blob": f"{index + 1:040x}",
                "size": len(payload),
                "sha256": hashlib.sha256(payload).hexdigest(),
            })
        (self.docs / "LICENSE.amdgpu").write_text("license")
        (self.docs / "WHENCE").write_text("provenance")
        (self.package / "firmware-lock.json").write_text(json.dumps({
            "schema": 1,
            "upstream_commit": MODULE.SOURCE_COMMIT,
            "license": "LICENSE.amdgpu",
            "provenance": "WHENCE",
            "files": entries,
        }))

    def tearDown(self):
        self.temp.cleanup()

    def _write_lock(self, mutate):
        path = self.package / "firmware-lock.json"
        lock = json.loads(path.read_text())
        mutate(lock)
        path.write_text(json.dumps(lock))

    def test_valid_package_passes(self):
        self.assertEqual(MODULE.verify_package(self.package)["schema"], 1)

    def test_missing_pair_member_fails(self):
        (self.firmware / Path(MODULE.FILES[0]).name).unlink()
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_digest_mismatch_fails(self):
        (self.firmware / Path(MODULE.FILES[0]).name).write_bytes(b"tampered")
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_unlisted_firmware_file_fails(self):
        (self.firmware / "psp_14_0_9_ta.bin").write_bytes(b"extra")
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_symlink_firmware_fails(self):
        target = self.firmware / Path(MODULE.FILES[0]).name
        target.unlink()
        target.symlink_to(self.firmware / Path(MODULE.FILES[1]).name)
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_hard_link_firmware_fails(self):
        target = self.firmware / Path(MODULE.FILES[0]).name
        alias = self.root / "outside-link"
        alias.hardlink_to(target)
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_unsafe_firmware_permissions_fail(self):
        target = self.firmware / Path(MODULE.FILES[0]).name
        target.chmod(0o666)
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_symlinked_directory_fails(self):
        real = self.package / "boot/system/data/firmware/amdgpu-real"
        self.firmware.rename(real)
        self.firmware.symlink_to(real, target_is_directory=True)
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_symlinked_documentation_file_fails(self):
        target = self.docs / "WHENCE"
        target.unlink()
        target.symlink_to(self.docs / "LICENSE.amdgpu")
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_invalid_blob_id_fails(self):
        self._write_lock(lambda lock: lock["files"][0].update(git_blob="not-a-git-blob"))
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_installed_path_mismatch_fails(self):
        self._write_lock(lambda lock: lock["files"][0].update(installed_path="../outside.bin"))
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)

    def test_unlisted_documentation_fails(self):
        (self.docs / "extra.txt").write_text("extra")
        with self.assertRaises(ValueError):
            MODULE.verify_package(self.package)


if __name__ == "__main__":
    unittest.main()
