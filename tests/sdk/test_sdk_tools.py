"""SDK closure/link gates and legacy CLI cache regressions using real GCC/ELF.

The small fixture SDK here isolates cache behavior; full runtime SDK evidence is
provided separately by sdk_flow_test.sh with a freshly packed actual runtime.
"""
import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/sdk"))
import pack_sdk


@unittest.skipUnless(shutil.which("g++") and shutil.which("ar"), "GCC/binutils required")
class SDKClosureTests(unittest.TestCase):
    def test_declared_closure_excludes_optional_v8_and_unrelated_modules(self):
        modules = pack_sdk.ub.discover_modules(str(ROOT))
        selected = pack_sdk.sdk_module_closure(modules)
        self.assertIn("v8_ultra", modules)  # actually discovered, not hidden by the test
        self.assertNotIn("v8_ultra", selected)
        self.assertEqual(set(selected), {"ucl", "ultra_core", "gfx_ultra", "quickjs", "js_ultra",
                                         "net_ultra", "webrt_ultra", "upal_ultra", "gfxvulkan_ultra", "icu_ultra"})
        with tempfile.TemporaryDirectory() as directory:
            manifest = Path(directory)/"ultra.ub.json"
            manifest.write_text(json.dumps({"name": "unrelated", "kind": "static_lib", "sources": ["missing.cpp"]}))
            modules["unrelated"] = pack_sdk.ub.Module(str(manifest), str(ROOT))
            self.assertEqual(pack_sdk.sdk_module_closure(modules), selected)

    def test_shared_link_rejects_real_unresolved_symbols(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, obj, library = root/"gate.cpp", root/"gate.o", root/"gate.so"
            source.write_text('extern "C" int unavailable_v8_function(); extern "C" int call(){return unavailable_v8_function();}\n')
            subprocess.run(["g++", "-fPIC", "-c", str(source), "-o", str(obj)], check=True)
            # The old permissive linker command actually succeeds on this defect.
            old = subprocess.run(["g++", "-shared", str(obj), "-o", str(library)], capture_output=True, text=True)
            self.assertEqual(old.returncode, 0, old.stderr)
            repaired = pack_sdk.link_shared([obj], library, [])
            self.assertNotEqual(repaired.returncode, 0)
            self.assertIn("unavailable_v8_function", repaired.stderr)

    def test_shared_link_positive_exports_a_real_callable_function(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, obj, library = root/"ok.cpp", root/"ok.o", root/"ok.so"
            source.write_text('extern "C" int sdk_answer(){return 42;}\n')
            subprocess.run(["g++", "-fPIC", "-c", str(source), "-o", str(obj)], check=True)
            result = pack_sdk.link_shared([obj], library, [])
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(ctypes.CDLL(str(library)).sdk_answer(), 42)


@unittest.skipUnless(shutil.which("g++") and shutil.which("ar"), "GCC/binutils required")
class SDKCacheTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="ultra-sdk-cache-")
        self.root = Path(self.temporary.name)
        self.sdk, self.app = self.root/"sdk", self.root/"app"
        for directory in (self.sdk/"include", self.sdk/"lib", self.app/"native"):
            directory.mkdir(parents=True)
        self.header = self.sdk/"include/value.hpp"
        self.header.write_text("#pragma once\n#define SDK_VALUE 3\nint external_number();\n")
        self.host = self.app/"native/host.cpp"
        self.host.write_text('#include <value.hpp>\n#include <cstdio>\nint main(){std::printf("%d\\n",SDK_VALUE + external_number());}\n')
        (self.app/"main.js").write_text("'embedded fixture';\n")
        (self.app/"ultra.app.json").write_text(json.dumps({"name": "demo", "entry": "main.js"}))
        (self.sdk/"sdk.json").write_text(json.dumps({"sdk_version": "test", "platform": "linux", "arch": "x64",
                                                   "files": {}, "link": {"system_dependencies": []}}))
        self.library(7)
        self.env = dict(os.environ, ULTRA_HOME=str(self.root/"home"), ULTRA_SDK=str(self.sdk))
        self.command = [sys.executable, str(ROOT/"ultra"), "build", "linux", "--release"]
        self.binary = self.app/"build/linux-release/demo"
        self.build()

    def tearDown(self):
        self.temporary.cleanup()

    def library(self, value):
        source, obj = self.root/"library.cpp", self.root/"library.o"
        source.write_text(f"int external_number(){{return {value};}}\n")
        subprocess.run(["g++", "-c", str(source), "-o", str(obj)], check=True)
        subprocess.run(["ar", "rcsD", str(self.sdk/"lib/libultra_runtime.a"), str(obj)], check=True)

    def build(self):
        result = subprocess.run(self.command, cwd=self.app, env=self.env, capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        return json.loads((self.app/"build/linux-release/ultra-build-report.json").read_text())

    def output(self):
        return subprocess.check_output([str(self.binary)], text=True).strip()

    def test_no_change_is_verified_cache_hit(self):
        report = self.build()
        self.assertEqual(report["cache"]["hits"], 2)
        self.assertEqual(report["cache"]["misses"], 0)
        self.assertEqual(self.output(), "10")

    def test_same_sdk_version_header_change_with_preserved_mtime_recompiles(self):
        stamp = self.header.stat()
        self.header.write_text(self.header.read_text().replace("SDK_VALUE 3", "SDK_VALUE 4"))
        os.utime(self.header, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
        report = self.build()
        self.assertEqual(report["cache"]["hits"], 1)
        self.assertEqual(report["cache"]["misses"], 1)
        self.assertEqual(self.output(), "11")

    def test_same_sdk_version_library_change_is_consumed_by_link(self):
        self.library(8)
        report = self.build()
        self.assertEqual(report["cache"]["hits"], 2)
        self.assertEqual(self.output(), "11")

    def test_same_size_cache_corruption_is_rebuilt_not_executed(self):
        index = json.loads((self.root/"home/cache/index.json").read_text())
        key = sorted(index["entries"])[0]
        obj = self.root/"home/cache/objects"/index["entries"][key]["path"]
        data = bytearray(obj.read_bytes()); data[len(data)//2] ^= 1; obj.write_bytes(data)
        report = self.build()
        self.assertEqual(report["cache"]["misses"], 1)
        self.assertEqual(self.output(), "10")

    def test_consumed_local_header_invalidation(self):
        local = self.app/"native/local.hpp"
        local.write_text("#define LOCAL_VALUE 10\n")
        self.host.write_text(self.host.read_text().replace('#include <value.hpp>', '#include <value.hpp>\n#include "local.hpp"')
                             .replace("SDK_VALUE + external_number()", "LOCAL_VALUE"))
        self.build()
        local.write_text("#define LOCAL_VALUE 20\n")
        self.build()
        self.assertEqual(self.output(), "20")

    def test_failed_compile_keeps_last_good_executable(self):
        previous = self.binary.read_bytes()
        self.host.write_text("this is not C++\n")
        result = subprocess.run(self.command, cwd=self.app, env=self.env, capture_output=True, text=True, timeout=30)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(previous, self.binary.read_bytes())
        self.assertEqual(self.output(), "10")


if __name__ == "__main__":
    unittest.main()
