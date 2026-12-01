"""Real source -> frontend -> IR -> C++ -> UBuild -> ELF -> pixels -> package tests."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
CLI = ROOT / "ultra"
SOURCE = ('<html><head><script type="application/ultra">const n: i32 = 1 + 1;'
          '</script></head><body style="background-color:#fff;color:#123456"><p>A{{ n }}</p></body></html>')


@unittest.skipUnless(sys.platform.startswith("linux") and shutil.which("g++") and shutil.which("ar"),
                     "native ELF E2E requires the Linux GCC-compatible toolchain")
class NativeE2E(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="ultra-native-e2e-")
        cls.root = Path(cls.temporary.name)
        cls.source, cls.out, cls.actions = cls.root/"app.ultra.html", cls.root/"output", cls.root/"actions"
        cls.source.write_text(SOURCE)
        cls.command = [sys.executable, str(CLI), "compile", str(cls.source), "--profile", "native-static-v0",
                       "--name", "native_test", "--out", str(cls.out), "--build-root", str(cls.actions),
                       "--width", "128", "--height", "80", "--jobs", "2"]
        result = subprocess.run(cls.command, capture_output=True, text=True, timeout=180)
        if result.returncode:
            cls.temporary.cleanup()
            raise AssertionError(result.stdout+result.stderr)
        result = subprocess.run(cls.command, capture_output=True, text=True, timeout=180)
        if result.returncode:
            raise AssertionError(result.stdout+result.stderr)
        cls.immediate_repeat = json.loads((cls.out/"compile-report.json").read_text())

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def build(self, source=SOURCE, *extra):
        self.source.write_text(source)
        result = subprocess.run(self.command+list(extra), capture_output=True, text=True, timeout=180)
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        return json.loads((self.out/"compile-report.json").read_text())

    def run_app(self, binary=None, *extra):
        return subprocess.run([str(binary or self.out/"native_test"), "--frame", str(self.out/"frame.ppm"),
                               "--report", str(self.out/"run.json"), "--text"]+list(extra),
                              capture_output=True, text=True, timeout=15, cwd=self.root,
                              env={"PATH": "", "HOME": str(self.root), "ULTRA_RENDERER_ROOT": "/nonexistent/renderer"})

    def test_actual_elf_runtime_text_and_exact_pixels(self):
        self.build()
        binary = self.out/"native_test"
        self.assertEqual(binary.read_bytes()[:4], b"\x7fELF")
        result = self.run_app()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "A2\n")
        self.assertIn("allocs=1 frees=1", result.stderr)
        report = json.loads((self.out/"run.json").read_text())
        self.assertEqual(report["result"], "PASS")
        self.assertEqual(report["runtime_abi"], "1.0")
        self.assertFalse(report["web_compatibility"])
        # Independent fixture/oracle: documented padding=16, scale=2, advance=12.
        pixels = bytearray(b"\xff\xff\xff" * (128*80))
        glyphs = [[0x0E,0x11,0x11,0x1F,0x11,0x11,0x11], [0x0E,0x11,0x01,0x06,0x08,0x10,0x1F]]
        for index, rows in enumerate(glyphs):
            for row, bits in enumerate(rows):
                for column in range(5):
                    if bits & (0x10 >> column):
                        for dy in range(2):
                            for dx in range(2):
                                x, y = 16+12*index+2*column+dx, 16+2*row+dy
                                begin = (128*y+x)*3
                                pixels[begin:begin+3] = b"\x12\x34\x56"
        self.assertEqual((self.out/"frame.ppm").read_bytes(), b"P6\n128 80\n255\n"+pixels)

    def test_incompatible_abi_stops_generated_app_before_initialization(self):
        self.build()
        # Intentional linker fault injection, NOT a substitute runtime success test.
        source = self.root/"abi-mismatch.cpp"
        source.write_text('#include "ultra/runtime_abi.h"\nextern "C" ultra_status __wrap_ultra_runtime_check_abi(uint32_t){return ULTRA_INCOMPATIBLE_ABI;}\n')
        binary = self.root/"incompatible"
        libraries = [next((self.actions/name).glob("*.a")) for name in ("gfx_ultra", "ultra_core", "ucl")]
        command = ["g++", "-std=c++20", "-O2", "-I"+str(ROOT/"core/include"), "-I"+str(ROOT/"gfx/include"),
                   "-I"+str(ROOT/"ucl/include"), str(self.out/"gen/main.cpp"), str(source),
                   "-Wl,--wrap=ultra_runtime_check_abi", *map(str,libraries), "-lpthread", "-ldl", "-o", str(binary)]
        result = subprocess.run(command, capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr)
        frame = self.root/"must-not-render.ppm"
        result = subprocess.run([str(binary), "--frame", str(frame)], capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 78, result.stderr)
        self.assertFalse(frame.exists())

    def test_changed_constant_changes_executable_and_output(self):
        self.build()
        old = (self.out/"native_test").read_bytes()
        report = self.build(SOURCE.replace("1 + 1", "1 + 2"))
        result = self.run_app()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "A3\n")
        self.assertNotEqual(old, (self.out/"native_test").read_bytes())
        self.assertEqual(sum(m["compiled"] for m in report["build"]["modules"]), 1)

    def test_no_change_reuses_all_tus_and_link(self):
        self.assertEqual(sum(m["compiled"] for m in self.immediate_repeat["build"]["modules"]), 0)
        self.assertTrue(all(not m["linked"] for m in self.immediate_repeat["build"]["modules"]))
        self.build()
        report = self.build()
        self.assertEqual(sum(m["compiled"] for m in report["build"]["modules"]), 0)
        self.assertTrue(all(not m["linked"] for m in report["build"]["modules"]))
        self.assertEqual({m["name"] for m in report["build"]["modules"]},
                         {"ucl", "ultra_core", "gfx_ultra", "native_native_test"})

    def test_invalid_source_has_structured_diagnostic_and_never_reports_success(self):
        self.source.write_text(SOURCE.replace("1 + 1", "true"))
        path = self.root/"diagnostic.json"
        result = subprocess.run(self.command+["--diagnostics", str(path)], capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 1)
        self.assertIn("E_TYPE", result.stderr)
        self.assertNotIn("BUILD PASS", result.stdout)
        self.assertFalse(json.loads(path.read_text())["ok"])
        self.assertFalse(json.loads((self.out/"compile-report.json").read_text())["ok"])

    def test_package_is_deterministic_and_runs_after_relocation_without_tools(self):
        archive = self.root/"package.tar.gz"
        report = self.build(SOURCE, "--package", str(archive))
        before = archive.read_bytes()
        self.build(SOURCE, "--package", str(archive))
        self.assertEqual(archive.read_bytes(), before)
        self.assertEqual(hashlib.sha256(before).hexdigest(), report["package"]["sha256"])
        unpacked = self.root/"moved-away"
        unpacked.mkdir(exist_ok=True)
        with tarfile.open(archive) as tar:
            for member in tar:
                self.assertTrue(member.isfile())
                self.assertNotIn("..", Path(member.name).parts)
                self.assertFalse(Path(member.name).is_absolute())
                path = unpacked/member.name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(tar.extractfile(member).read())
                path.chmod(member.mode)
        package = unpacked/"native_test"
        self.assertEqual({p.name for p in (package/"bin").iterdir()}, {"native_test"})
        manifest = json.loads((package/"app.json").read_text())
        self.assertEqual(manifest["runtime_abi"], "1.0")
        self.assertEqual(manifest["binary_sha256"], hashlib.sha256((package/"bin/native_test").read_bytes()).hexdigest())
        result = self.run_app(package/"bin/native_test")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "A2\n")
        dependencies = " ".join(manifest["system_libraries"]).lower()
        for forbidden in ("python", "node", "v8", "quickjs", "icu", "ssl", "blink"):
            self.assertNotIn(forbidden, dependencies)
        symbols = subprocess.run(["nm", "-C", str(package/"bin/native_test")], capture_output=True, text=True, check=True).stdout
        self.assertNotIn("JS_Eval", symbols)
        self.assertNotIn("ultra::net::ExecuteRequest", symbols)

    def test_runtime_io_errors_are_nonzero_not_a_false_pass(self):
        self.build()
        result = self.run_app(None, "--frame", str(self.root/"missing-dir/frame.ppm"))
        self.assertEqual(result.returncode, 74, result.stderr)
        if Path("/dev/full").exists():
            result = self.run_app(None, "--frame", "/dev/full")
            self.assertEqual(result.returncode, 74, result.stderr)
            result = self.run_app(None, "--report", "/dev/full")
            self.assertEqual(result.returncode, 74, result.stderr)
        result = self.run_app(None, "--unknown")
        self.assertEqual(result.returncode, 64)

    def test_profile_selection_is_explicit_and_check_does_not_build(self):
        self.source.write_text(SOURCE)
        result = subprocess.run([sys.executable, str(CLI), "compile", str(self.source)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        check_out = self.root/"must-not-exist"
        result = subprocess.run(self.command+["--check", "--out", str(check_out)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(check_out.exists())


if __name__ == "__main__":
    unittest.main()
