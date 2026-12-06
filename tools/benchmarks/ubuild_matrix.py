#!/usr/bin/env python3
"""Repeatable local UBuild matrix on COPIES of real core/UCL/GFX sources.

No working source is edited. Filesystem cache is not flushed: 'clean' means no
UBuild outputs, not a cold kernel/disk cache. Run without other heavy processes.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--output", default=str(ROOT/"build/ubuild-benchmark.json"))
    args = parser.parse_args()
    if args.repeats < 1 or not Path("/usr/bin/time").is_file():
        parser.error("positive repeats and /usr/bin/time (GNU time) are required")
    env = dict(os.environ, SOURCE_DATE_EPOCH="0", LC_ALL="C", TZ="UTC")
    records, validations = [], []
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    dirty = bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT, text=True).strip())
    with tempfile.TemporaryDirectory(prefix="ultra-build-matrix-") as directory:
        base = Path(directory)
        fixture, out = base/"project", base/"actions"
        fixture.mkdir()
        for name in ("core", "ucl", "gfx"):
            shutil.copytree(ROOT/name, fixture/name)
        shutil.copyfile(ROOT/"THIRD-PARTY-NOTICES.md", fixture/"THIRD-PARTY-NOTICES.md")
        (fixture/"app").mkdir()
        (fixture/"app/ultra.ub.json").write_text(json.dumps({
            "name": "bench_app", "kind": "executable", "sources": ["${ROOT}/gfx/tests/gfx_tests.cpp"],
            "include_dirs": ["${ROOT}/gfx/include", "${ROOT}/core/include"], "deps": ["gfx_ultra"]}))
        source = fixture/"gfx/src/font5x7.cpp"
        header = fixture/"gfx/include/ultra/gfx/framebuffer.hpp"
        original_source, original_header = source.read_text(), header.read_text()
        def timed(command, scenario, jobs, repeat, build=True):
            stats = base/"time.txt"
            start = time.perf_counter()
            result = subprocess.run(["/usr/bin/time", "-f", "%e %M", "-o", str(stats)]+command,
                                    cwd=fixture, env=env, capture_output=True, text=True, timeout=240)
            elapsed = time.perf_counter()-start
            if result.returncode:
                raise RuntimeError(f"{scenario} failed: {result.stdout}\n{result.stderr}")
            _time, rss = stats.read_text().split()
            entry = {"scenario": scenario, "jobs": jobs, "repeat": repeat, "command": command,
                     "wall_s": round(elapsed, 6), "max_child_rss_kib": int(rss), "exit": 0}
            if build:
                report = json.loads((out/"build-report.json").read_text())
                entry.update(compiled=sum(m["compiled"] for m in report["modules"]),
                             reused=sum(m["reused"] for m in report["modules"]),
                             linked=sum(m["linked"] for m in report["modules"]),
                             link_command_s=round(sum(m["link_command_s"] for m in report["modules"]), 6),
                             artifacts={m["name"]: m["sha256"] for m in report["modules"]},
                             modules=report["modules"])
            records.append(entry)
            print(f"jobs={jobs} repeat={repeat} {scenario}: {elapsed:.3f}s RSS={rss}KiB "
                  f"compiled={entry.get('compiled', '-')} reused={entry.get('reused', '-')}", flush=True)
            return entry
        for jobs in (1, 2):
            for repeat in range(1, args.repeats+1):
                source.write_text(original_source); header.write_text(original_header)
                if out.exists(): shutil.rmtree(out)
                command = [sys.executable, str(ROOT/"tools/uboot/uboot.py"), "--root", str(fixture),
                           "--out", str(out), "--jobs", str(jobs)]
                build = command+["build", "core_tests", "ucl_tests", "bench_app"]
                timed(build, "clean_outputs", jobs, repeat)
                hit = timed(build, "no_change", jobs, repeat)
                assert hit["compiled"] == 0 and hit["linked"] == 0, hit
                changed_source = original_source.replace("{'A', {0x0E", "{'A', {0x1F", 1)
                assert changed_source != original_source
                source.write_text(changed_source)
                changed = timed(build, "one_source_edit", jobs, repeat)
                assert changed["compiled"] == 1, changed
                header.write_text(original_header + "\nnamespace ultra::gfx { constexpr int kBenchmarkHeaderToken = 1; }\n")
                timed(build, "one_header_content_edit", jobs, repeat)
                (out/"bench_app/bench_app").unlink()
                recovery = timed(build, "deleted_executable_relink", jobs, repeat)
                assert recovery["compiled"] == 0 and recovery["linked"] == 1, recovery
                obj = next((out/"ultra_core").glob("version.cpp.*.o"))
                data = bytearray(obj.read_bytes()); data[-1] ^= 1; obj.write_bytes(data)
                recovery = timed(build, "corrupt_object_recompile", jobs, repeat)
                assert recovery["compiled"] == 1, recovery
                package = timed(command+["pack", "bench_app"], "legacy_uboot_package", jobs, repeat, build=False)
                archive = next((out/"dist").glob("*.tar.gz"))
                package.update(package_sha256=digest(archive), package_bytes=archive.stat().st_size)
                for name in ("core_tests", "ucl_tests", "bench_app"):
                    result = subprocess.run([str(out/name/name)], cwd=fixture, env=env,
                                            capture_output=True, text=True, timeout=30)
                    if result.returncode:
                        raise RuntimeError(result.stdout+result.stderr)
                    validations.append({"jobs": jobs, "repeat": repeat, "name": name, "exit": 0,
                                        "tail": (result.stdout+result.stderr).splitlines()[-3:]})
    groups = []
    for jobs in (1, 2):
        for scenario in dict.fromkeys(entry["scenario"] for entry in records):
            samples = [entry for entry in records if entry["jobs"] == jobs and entry["scenario"] == scenario]
            group = {"jobs": jobs, "scenario": scenario, "samples": len(samples),
                     "wall_median_s": statistics.median(entry["wall_s"] for entry in samples),
                     "wall_min_s": min(entry["wall_s"] for entry in samples),
                     "wall_max_s": max(entry["wall_s"] for entry in samples),
                     "max_child_rss_kib": max(entry["max_child_rss_kib"] for entry in samples)}
            if "compiled" in samples[0]:
                group.update(compiled=[entry["compiled"] for entry in samples], reused=[entry["reused"] for entry in samples],
                             linked=[entry["linked"] for entry in samples],
                             link_command_median_s=statistics.median(entry["link_command_s"] for entry in samples))
            groups.append(group)
    clean = [entry["artifacts"] for entry in records if entry["scenario"] == "clean_outputs"]
    result = {"format": "ultra.build-benchmark.v1", "source_commit": commit, "working_tree_dirty": dirty,
              "driver_sha256": digest(__file__), "environment": {"platform": platform.platform(), "cpu_count": os.cpu_count(),
                  "python": sys.version, "compiler": subprocess.check_output(["g++", "--version"], text=True).splitlines()[0],
                  "source_date_epoch": 0, "timestamp_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())},
              "workload": "real core/UCL/GFX sources; actual core/ucl tests and GFX test main as a packable executable; actual TU count recorded per sample",
              "limits": ["same virtualized host; no kernel cache flush", "no old-UBuild speed comparison",
                  "GNU time max RSS is largest child high-water mark, not aggregate tree peak",
                  "header edit adds an unused declaration; this measures dependency invalidation, not API/ABI redesign",
                  "legacy UBuild tar packaging embeds timestamps and is not promised byte-reproducible",
                  "local action reuse is not CAS restore or daemon performance"],
              "clean_artifacts_byte_identical": all(entry == clean[0] for entry in clean),
              "groups": groups, "samples": records, "runtime_validations": validations}
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(result, indent=2)+"\n")
    print(f"wrote {output}; clean byte identity = {result['clean_artifacts_byte_identical']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
