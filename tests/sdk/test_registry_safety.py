"""Local disposable archive/registry security tests; no remote SDK is trusted here."""
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
REGISTRY = ROOT/"tools/registry/registry.py"
ID = "ultra-sdk-0.1.0-linux-x64"


class RegistrySafetyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="ultra-registry-security-")
        self.root = Path(self.temp.name)
        self.registry, self.installed = self.root/"registry", self.root/"installed"
        self.call("init", str(self.registry), ok=True)

    def tearDown(self):
        self.temp.cleanup()

    def call(self, *args, ok=None):
        result = subprocess.run([sys.executable, str(REGISTRY)]+list(args), capture_output=True, text=True, timeout=20)
        if ok is True:
            self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        elif ok is False:
            self.assertNotEqual(result.returncode, 0, result.stdout+result.stderr)
        return result

    def package(self, payload=None, files=None, extra=None):
        payload = {"VERSION": b"test\n"} if payload is None else payload
        if files is None:
            files = {name: {"sha256": hashlib.sha256(data).hexdigest(), "size": len(data)} for name, data in payload.items()}
        manifest = {"sdk_format": 1, "sdk_version": "0.1.0", "platform": "linux", "arch": "x64", "files": files}
        archive = self.root/(ID+".tar.gz")
        with tarfile.open(archive, "w:gz") as tar:
            for name, data in {**payload, "sdk.json": json.dumps(manifest).encode()}.items():
                entry = tarfile.TarInfo(ID+"/"+name); entry.size = len(data)
                tar.addfile(entry, io.BytesIO(data))
            for entry, data in extra or []:
                tar.addfile(entry, io.BytesIO(data) if data is not None else None)
        self.call("add", str(self.registry), str(archive), ok=True)

    def install(self, ok):
        return self.call("install", "linux", "--from", str(self.registry), "--dest", str(self.installed), ok=ok)

    def test_empty_manifest_cannot_verify_nothing_as_success(self):
        self.package(payload={}, files={})
        self.install(ok=False)
        self.assertFalse((self.installed/ID).exists())

    def test_manifest_cannot_read_outside_extraction_root(self):
        sentinel = self.root/"outside.txt"
        sentinel.write_bytes(b"local security fixture")
        self.package(payload={}, files={str(sentinel): {"sha256": hashlib.sha256(sentinel.read_bytes()).hexdigest(),
                                                        "size": sentinel.stat().st_size}})
        self.install(ok=False)
        self.assertEqual(sentinel.read_bytes(), b"local security fixture")

    def test_uninstall_cannot_delete_a_sibling_directory(self):
        self.installed.mkdir()
        keep = self.root/"keep"; keep.mkdir(); (keep/"marker").write_text("keep")
        result = self.call("uninstall", "../keep", "--dest", str(self.installed))
        self.assertTrue((keep/"marker").is_file(), "uninstall traversed outside its SDK root")
        self.assertNotEqual(result.returncode, 0)

    def test_reinstall_checks_contents_instead_of_trusting_receipt(self):
        self.package()
        self.install(ok=True)
        (self.installed/ID/"VERSION").write_text("corrupted\n")
        self.install(ok=False)

    def test_empty_registry_verify_is_not_a_pass(self):
        self.call("verify", str(self.registry), ok=False)

    def test_archive_traversal_is_rejected_before_writing(self):
        entry = tarfile.TarInfo(ID + "/../../escaped")
        entry.size = 4
        self.package(extra=[(entry, b"nope")])
        self.install(ok=False)
        self.assertFalse((self.root/"escaped").exists())
        self.assertFalse((self.installed/"escaped").exists())

    def test_archive_links_are_rejected_even_when_hashes_match(self):
        entry = tarfile.TarInfo(ID + "/alias")
        entry.type, entry.linkname = tarfile.SYMTYPE, "VERSION"
        metadata = {"sha256": hashlib.sha256(b"test\n").hexdigest(), "size": 5}
        self.package(files={"VERSION": metadata, "alias": metadata}, extra=[(entry, None)])
        self.install(ok=False)

    def test_duplicate_archive_paths_are_rejected(self):
        entry = tarfile.TarInfo(ID + "/VERSION"); entry.size = 5
        self.package(extra=[(entry, b"test\n")])
        self.install(ok=False)

    def test_positive_verified_install_and_offline_reuse(self):
        self.package()
        self.install(ok=True)
        self.assertEqual((self.installed/ID/"VERSION").read_text(), "test\n")
        self.install(ok=True)
        self.assertTrue((self.installed/"current").is_symlink())


if __name__ == "__main__":
    unittest.main()
