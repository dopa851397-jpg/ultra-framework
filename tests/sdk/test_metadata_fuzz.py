"""Deterministic hostile metadata fuzzing over the real SDK validators, not extraction mocks."""
import importlib.util
from pathlib import Path
import random
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("fuzz_integrity", ROOT/"tools/sdk/integrity.py")
integrity = importlib.util.module_from_spec(spec)
spec.loader.exec_module(integrity)

class MetadataFuzzTests(unittest.TestCase):
    def test_seeded_metadata_and_paths(self):
        rng = random.Random(0x504832)
        corpus = ["../escape", "/absolute", "good/file", "", "a\\b", "a:b", "x\x00y", "a/./b", "x"*4097,
                  "\ud800", "line\nname", "test.bin"]
        values = [None, True, -1, 0, 123, "bad", [], {}, {"sha256": "f"*64, "size": 0}]
        with tempfile.TemporaryDirectory(prefix="ultra-metadata-fuzz-") as root:
            for index in range(10000):
                path = rng.choice(corpus)
                if rng.randrange(2):
                    at = rng.randrange(len(path)+1)
                    path = path[:at] + chr(rng.randrange(256)) + path[at:]
                try:
                    parsed = integrity.safe_relative(path)
                    self.assertFalse(parsed.is_absolute())
                    self.assertTrue(all(p not in ("", ".", "..") for p in path.split("/")))
                except ValueError:
                    pass
                count, errors = integrity.verify_files(root, {path: rng.choice(values)})
                self.assertEqual(count, 1)
                self.assertTrue(errors, (index, path))  # the fixture root has NO authorized payload

    def test_control_long_and_surrogate_paths_are_diagnostics(self):
        for path in ("name\nforged", "name\tvalue", "name\x7f", "\ud800", "x"*256, "a/"+"é"*128):
            with self.assertRaises(ValueError):
                integrity.safe_relative(path)
