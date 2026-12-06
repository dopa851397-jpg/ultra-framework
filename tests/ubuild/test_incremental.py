"""Regression tests use real GCC/ar/ELF programs, never compiler mocks."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
UBOOT = Path(os.environ.get("UBOOT_UNDER_TEST", ROOT / "tools/uboot/uboot.py"))


@unittest.skipUnless(shutil.which("g++") and shutil.which("ar"), "GCC/binutils required")
class IncrementalTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="ultra-build-test-")
        self.root = Path(self.tmp.name)
        self.env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
        self.write("value.h", "#define VALUE 1\n")
        self.write("main.cpp", '#include "value.h"\n#include <cstdio>\nint main(){std::printf("%d\\n",VALUE);}\n')
        self.manifest(sources=["main.cpp"])

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, path, text):
        p = self.root / path
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        return p

    def manifest(self, sub="", **kwargs):
        m = {"name": "probe", "kind": "executable", "std": "c++20", "include_dirs": ["."]}
        m.update(kwargs)
        return self.write(str(Path(sub) / "ultra.ub.json"), json.dumps(m))

    def build(self, *names, ok=True):
        cmd = ["python3", str(UBOOT), "--root", str(self.root), "--jobs", "2", "build", *names]
        r = subprocess.run(cmd, capture_output=True, text=True, env=self.env, timeout=30)
        if ok:
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        else:
            self.assertNotEqual(r.returncode, 0, "unexpected build success:\n" + r.stdout)
        return r

    def binary(self, name="probe"):
        return self.root / "build" / name / name

    def output(self, name="probe"):
        return subprocess.check_output([str(self.binary(name))], text=True, timeout=5).strip()

    def record(self, name="probe"):
        return json.loads((self.root / "build" / name / ".build.json").read_text())

    def test_header_content_change_with_same_timestamp(self):
        self.build()
        self.assertEqual(self.output(), "1")
        p = self.root / "value.h"
        st = p.stat()
        p.write_text("#define VALUE 2\n")
        os.utime(p, ns=(st.st_atime_ns, st.st_mtime_ns))
        self.build()
        self.assertEqual(self.output(), "2")

    def test_no_change_reuses_objects_and_link(self):
        self.build()
        st = self.binary().stat().st_mtime_ns
        r = self.build()
        self.assertEqual(st, self.binary().stat().st_mtime_ns)
        self.assertIn("up to date", r.stdout)

    def test_source_edit_rebuilds_only_affected_translation_unit(self):
        self.write("other.cpp", "int other(){return 8;}\n")
        self.manifest(sources=["main.cpp", "other.cpp"])
        self.build()
        before = {Path(p).name: Path(p).stat().st_mtime_ns for p in self.record()["objects"]}
        self.write("main.cpp", '#include <cstdio>\nint main(){std::puts("new");}\n')
        self.build()
        after = {Path(p).name: Path(p).stat().st_mtime_ns for p in self.record()["objects"]}
        self.assertEqual(sum(before[k] != after[k] for k in before), 1)
        self.assertEqual(self.output(), "new")

    def test_deleted_output_is_relinked(self):
        self.build()
        self.binary().unlink()
        self.build()
        self.assertTrue(self.binary().is_file())
        self.assertEqual(self.output(), "1")

    def test_corrupted_output_is_relinked(self):
        self.build()
        self.binary().write_bytes(b"not an ELF")
        self.build()
        self.assertEqual(self.output(), "1")

    def test_corrupted_object_is_recompiled(self):
        self.build()
        obj = Path(self.record()["objects"][0])
        obj.write_bytes(b"wrong object")
        self.build()
        self.assertEqual(self.output(), "1")

    def test_missing_source_pattern_is_error(self):
        self.manifest(name="empty", kind="static_lib", sources=["missing/*.cpp"])
        self.build(ok=False)
        self.assertFalse((self.root / "build/empty/libempty.a").exists())

    def test_one_unmatched_pattern_is_not_silently_ignored(self):
        self.manifest(sources=["main.cpp", "lost.cpp"])
        self.build(ok=False)

    def test_same_basename_sources_do_not_collide(self):
        self.write("a/value.cpp", "int left(){return 20;}\n")
        self.write("b/value.cpp", "int right(){return 22;}\n")
        self.write("main.cpp", '#include <cstdio>\nint left();int right();int main(){std::printf("%d\\n",left()+right());}\n')
        self.manifest(sources=["main.cpp", "a/*.cpp", "b/*.cpp"])
        self.build()
        self.assertEqual(self.output(), "42")

    def test_removed_source_disappears_from_archive(self):
        self.write("a.cpp", "int left(){return 1;}\n")
        self.write("b.cpp", "int removed(){return 2;}\n")
        self.manifest(name="lib", kind="static_lib", sources=["a.cpp", "b.cpp"])
        self.build()
        self.manifest(name="lib", kind="static_lib", sources=["a.cpp"])
        (self.root / "b.cpp").unlink()
        self.build()
        archive = self.root / "build/lib/liblib.a"
        symbols = subprocess.check_output(["nm", "-C", str(archive)], text=True)
        self.assertNotIn("removed()", symbols)
        self.assertEqual(len(self.record("lib")["objects"]), 1)

    def test_failed_compile_does_not_mark_new_input_as_built(self):
        self.build()
        good = self.binary().read_bytes()
        self.write("main.cpp", "int main( invalid\n")
        self.build(ok=False)
        self.assertEqual(self.binary().read_bytes(), good, "last good artifact must remain intact")
        self.build(ok=False)
        self.write("main.cpp", '#include <cstdio>\nint main(){std::puts("recovered");}\n')
        self.build()
        self.assertEqual(self.output(), "recovered")

    def test_new_header_shadowing_existing_include_invalidates(self):
        self.write("first/.keep", "")
        self.write("second/value.h", "#define VALUE 10\n")
        self.write("main.cpp", '#include <value.h>\n#include <cstdio>\nint main(){std::printf("%d\\n",VALUE);}\n')
        self.manifest(sources=["main.cpp"], include_dirs=["first", "second"])
        self.build()
        self.assertEqual(self.output(), "10")
        self.write("first/value.h", "#define VALUE 20\n")
        self.build()
        self.assertEqual(self.output(), "20")

    def test_paths_with_spaces_and_hash(self):
        self.write("with spaces/value #1.h", "#define NUMBER 17\n")
        self.write("main.cpp", '#include "value #1.h"\n#include <cstdio>\nint main(){std::printf("%d\\n",NUMBER);}\n')
        self.manifest(sources=["main.cpp"], include_dirs=["with spaces"])
        self.build()
        self.write("with spaces/value #1.h", "#define NUMBER 19\n")
        self.build()
        self.assertEqual(self.output(), "19")

    def test_manifest_defines_are_action_inputs(self):
        self.write("main.cpp", '#include <cstdio>\nint main(){std::printf("%d\\n",NUMBER);}\n')
        self.manifest(sources=["main.cpp"], defines=["NUMBER=5"])
        self.build()
        self.manifest(sources=["main.cpp"], defines=["NUMBER=7"])
        self.build()
        self.assertEqual(self.output(), "7")

    def test_transitive_header_and_library_change_relinks_consumer(self):
        self.write("lib/value.h", "#define NUMBER 1\n")
        self.write("lib/value.cpp", '#include "value.h"\nint value(){return NUMBER;}\n')
        self.manifest("lib", name="lib", kind="static_lib", sources=["value.cpp"])
        self.write("main.cpp", '#include <cstdio>\nint value();int main(){std::printf("%d\\n",value());}\n')
        self.manifest(sources=["main.cpp"], deps=["lib"])
        self.build("probe")
        self.write("lib/value.h", "#define NUMBER 2\n")
        self.build("probe")
        self.assertEqual(self.output(), "2")

    def test_compiler_executable_change_invalidates(self):
        wrapper = self.write("compiler", '#!/bin/sh\nexec /usr/bin/g++ -DNUMBER=11 "$@"\n')
        wrapper.chmod(0o755)
        self.env["CXX"] = str(wrapper)
        self.write("main.cpp", '#include <cstdio>\nint main(){std::printf("%d\\n",NUMBER);}\n')
        self.build()
        self.assertEqual(self.output(), "11")
        wrapper.write_text('#!/bin/sh\nexec /usr/bin/g++ -DNUMBER=12 "$@"\n')
        self.build()
        self.assertEqual(self.output(), "12")

    def test_custom_library_change_relinks_using_real_linker_inputs(self):
        source = self.write("vendor/number.cpp", "int number(){return 3;}\n")
        archive = self.root / "vendor/libnumbers.a"
        obj = self.root / "vendor/number.o"
        def archive_number(value):
            source.write_text(f"int number(){{return {value};}}\n")
            subprocess.run(["g++", "-c", str(source), "-o", str(obj)], check=True)
            subprocess.run(["ar", "rcsD", str(archive), str(obj)], check=True)
        archive_number(3)
        self.write("main.cpp", '#include <cstdio>\nint number();int main(){std::printf("%d\\n",number());}\n')
        self.manifest(sources=["main.cpp"], ldflags=["-L" + str(archive.parent)], link=["numbers"])
        self.build()
        self.assertEqual(self.output(), "3")
        archive_number(4)
        self.build()
        self.assertEqual(self.output(), "4")

    def test_generated_manifest_outside_discovery_tree(self):
        self.build()
        manifest = self.write("build/generated/ultra.ub.json", json.dumps({
            "name": "generated", "kind": "executable", "sources": ["${ROOT}/main.cpp"],
            "include_dirs": ["${ROOT}"]}))
        r = subprocess.run(["python3", str(UBOOT), "--root", str(self.root),
                            "--manifest", str(manifest), "build", "generated"],
                           capture_output=True, text=True, timeout=30)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(self.output("generated"), "1")

    def test_dependency_cycle_is_an_error(self):
        self.manifest(sources=["main.cpp"], deps=["probe"])
        self.build(ok=False)

    def test_module_name_cannot_escape_output_directory(self):
        self.manifest(name="../escape", sources=["main.cpp"])
        self.build(ok=False)
        self.assertFalse((self.root / "escape").exists())

    def test_invalid_jobs_is_a_clean_diagnostic(self):
        r = subprocess.run(["python3", str(UBOOT), "--root", str(self.root), "--jobs", "0", "build"], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertNotIn("Traceback", r.stderr)


if __name__ == "__main__":
    unittest.main()
