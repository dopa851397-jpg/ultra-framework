"""Real ELF and child-test cases for fail-closed reporting/release gates."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
UBOOT = ROOT / "tools/uboot/uboot.py"
GATE = ROOT / "tools/audit-glibc-symbols.sh"


@unittest.skipUnless(shutil.which("g++") and shutil.which("objdump"), "GCC/binutils required")
class GateTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="ultra-gate-test-")
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def gate(self, path, ceiling="999.0"):
        return subprocess.run([str(GATE), str(path), ceiling, "999.0", "999.0"],
                              capture_output=True, text=True, timeout=10)

    def test_missing_file_cannot_pass_symbol_gate(self):
        self.assertNotEqual(self.gate(self.root / "missing").returncode, 0)

    def test_text_file_cannot_pass_symbol_gate(self):
        p = self.root / "not-elf"
        p.write_text("hello")
        self.assertNotEqual(self.gate(p).returncode, 0)

    def test_static_archive_is_not_a_minimum_runtime_proof(self):
        p = self.root / "empty.a"
        subprocess.run(["ar", "rcs", str(p)], check=True)
        self.assertNotEqual(self.gate(p).returncode, 0)

    def test_real_elf_versions_pass_high_ceiling_fail_low(self):
        source = self.root / "main.cpp"
        binary = self.root / "main"
        source.write_text('#include <cstdio>\nint main(){std::puts("native");}\n')
        subprocess.run(["g++", str(source), "-o", str(binary)], check=True)
        self.assertEqual(self.gate(binary).returncode, 0)
        self.assertEqual(self.gate(binary, "0.0").returncode, 1)

    def run_test_binary(self, code, *, timeout=2, expected=0, strict=False):
        (self.root / "main.cpp").write_text(code)
        (self.root / "ultra.ub.json").write_text(json.dumps({
            "name": "test_probe", "kind": "test", "sources": ["main.cpp"]}))
        cmd = ["python3", str(UBOOT), "--root", str(self.root), "--jobs", "1",
               "--test-timeout", str(timeout)]
        if strict:
            cmd.append("--fail-on-skip")
        r = subprocess.run(cmd + ["test"], capture_output=True, text=True, timeout=30)
        self.assertEqual(r.returncode, expected, r.stdout + r.stderr)
        return json.loads((self.root / "build/test-report.json").read_text())

    def test_all_skipped_returns_77_not_success(self):
        r = self.run_test_binary('#include <cstdio>\nint main(){std::puts("SKIP: fixture unavailable");return 77;}\n', expected=77)
        self.assertEqual(r["passed"], 0)
        self.assertEqual(r["skipped"], 1)
        self.assertEqual(r["tests"][0]["status"], "SKIP")

    def test_partial_subsuite_is_visible(self):
        r = self.run_test_binary('#include <cstdio>\nint main(){std::puts("X11: 20 checks passed\\nWayland: SKIP - no compositor");}\n')
        self.assertEqual(r["passed"], 0)
        self.assertEqual(r["partial"], 1)
        self.assertEqual(len(r["tests"][0]["skip_reasons"]), 1)

    def test_fail_on_skip_rejects_partial(self):
        self.run_test_binary('#include <cstdio>\nint main(){std::puts("SKIP: one section unavailable");}\n', strict=True, expected=1)

    def test_failure_cannot_be_hidden_by_skip_message(self):
        r = self.run_test_binary('#include <cstdio>\nint main(){std::puts("SKIP: another section");return 1;}\n', expected=1)
        self.assertEqual(r["failed"], 1)

    def test_test_deadline_is_reported(self):
        r = self.run_test_binary('#include <unistd.h>\nint main(){sleep(10);}\n', timeout=0.1, expected=1)
        self.assertEqual(r["tests"][0]["status"], "TIMEOUT")

    def test_no_test_targets_is_error(self):
        (self.root / "main.cpp").write_text("int main(){}\n")
        (self.root / "ultra.ub.json").write_text(json.dumps({"name": "app", "kind": "executable", "sources": ["main.cpp"]}))
        r = subprocess.run(["python3", str(UBOOT), "--root", str(self.root), "test"], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)


if __name__ == "__main__":
    unittest.main()
