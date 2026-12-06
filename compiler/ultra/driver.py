"""Developer-facing native compiler driver; the produced app needs no Python."""
import argparse
from contextlib import contextmanager
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tarfile
import tempfile

from . import canonical_json, compile_source
from .codegen import emit_cpp
from .model import Diagnostic, MAX_SOURCE_BYTES, PROFILE, Source

ROOT = Path(__file__).resolve().parents[2]


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write_atomic(path, data):
    path = Path(path)
    if isinstance(data, str):
        data = data.encode("utf-8")
    if path.is_file() and path.read_bytes() == data:
        return
    fd, temp = tempfile.mkstemp(prefix=".native-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
        os.replace(temp, path)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)


@contextmanager
def compilation_lock(out):
    import fcntl
    with (out / ".native.lock").open("a") as stream:
        fcntl.flock(stream, fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(stream, fcntl.LOCK_UN)


def package_app(binary, scene, name, destination):
    # Use readelf, not ldd: do not execute the file while inspecting dependencies.
    result = subprocess.run(["readelf", "-d", str(binary)], capture_output=True, text=True, check=True, timeout=30)
    needed = sorted(re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", result.stdout))
    manifest = {"format": "ultra.native-package.v0", "profile": PROFILE, "runtime_abi": "1.0",
                "source_sha256": scene["source_sha256"], "binary_sha256": sha(binary),
                "platform": platform.system().lower(), "arch": platform.machine(),
                "runtime_modules": scene["runtime_modules"], "system_libraries": needed,
                "web_compatibility": False, "executable": "bin/" + name}
    readme = (f"# {name}\n\nNative-static-v0 Linux experimental app, built on {platform.platform()}.\n"
              f"Run: ./bin/{name} --frame frame.ppm --report run.json --text\n\n"
              "No Python/Node/Bun/SDK/source checkout is needed to execute this binary.\n"
              "The host must provide the ABI-compatible C/C++ system libraries in app.json.\n"
              "A package from a newer glibc host is NOT certified for older Linux systems.\n"
              "UCL may probe optional host GPU libraries; the output uses the software framebuffer.\n"
              "This is fixed text/constant rendering, NOT a browser, HTML5, JS/DOM or UltraCC.\n"
              "Ultra's own redistribution license remains an owner decision; this is a local engineering artifact.\n")
    files = {"bin/" + name: (binary.read_bytes(), 0o755),
             "app.json": (canonical_json(manifest).encode(), 0o644),
             "README.md": (readme.encode(), 0o644),
             "THIRD-PARTY-NOTICES.md": ((ROOT / "THIRD-PARTY-NOTICES.md").read_bytes(), 0o644)}
    destination = Path(destination).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix=".package-", dir=destination.parent)
    try:
        with os.fdopen(fd, "wb") as output:
            with gzip.GzipFile(filename="", mode="wb", fileobj=output, mtime=0) as compressed:
                with tarfile.open(fileobj=compressed, mode="w", format=tarfile.PAX_FORMAT) as archive:
                    for relative, (data, mode) in sorted(files.items()):
                        entry = tarfile.TarInfo(name + "/" + relative)
                        entry.size, entry.mode, entry.mtime = len(data), mode, 0
                        archive.addfile(entry, io.BytesIO(data))
        os.replace(temporary, destination)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)
    return {"path": str(destination), "sha256": sha(destination), "bytes": destination.stat().st_size,
            "system_libraries": needed}


def command(args):
    import sys
    source_path = Path(args.source).resolve()
    name = args.name
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]{0,63}", name):
        print("ultra compile: --name requires 1-64 ASCII letters/digits/_/- (starting with a letter/digit)", file=sys.stderr)
        return 2
    if args.package and (args.check or args.emit_only):
        print("ultra compile: --package requires a native build, not --check/--emit-only", file=sys.stderr)
        return 2
    if args.jobs < 1:
        print("ultra compile: --jobs must be positive", file=sys.stderr)
        return 2
    try:
        if not source_path.is_file():
            raise OSError("source must be a regular file: " + str(source_path))
        # Bound source size before parsing; no network or external resource resolution.
        with source_path.open("rb") as stream:
            raw = stream.read(MAX_SOURCE_BYTES + 1)
        try:
            text = raw.decode("utf-8")
        except UnicodeError as exc:
            raise Diagnostic("E_ENCODING", "source is not valid UTF-8", Source("", str(source_path)).span(0)) from exc
        passes = compile_source(text, source_path.name, args.width, args.height)
    except Diagnostic as exc:
        if not args.check and Path(args.out).is_dir():
            write_atomic(Path(args.out) / "compile-report.json", canonical_json({
                "ok": False, "stage": "frontend", "profile": PROFILE, "diagnostics": [exc.json()]}))
        if args.diagnostics:
            dest = Path(args.diagnostics)
            dest.parent.mkdir(parents=True, exist_ok=True)
            write_atomic(dest, canonical_json({"ok": False, "diagnostics": [exc.json()]}))
        print(exc, file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"ultra compile: {exc}", file=sys.stderr)
        return 2
    if args.diagnostics:
        dest = Path(args.diagnostics)
        dest.parent.mkdir(parents=True, exist_ok=True)
        write_atomic(dest, canonical_json({"ok": True, "diagnostics": []}))
    if args.check:
        print(f"ultra compile: {PROFILE} CHECK PASS ({source_path.name}); no executable built")
        return 0
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    try:
        with compilation_lock(out):
            write_atomic(out / "input.ultra.html", raw)
            for key, value in passes.items():
                write_atomic(out / (key + ".json"), canonical_json(value))
            (out / "gen").mkdir(exist_ok=True)
            write_atomic(out / "gen/main.cpp", emit_cpp(passes["scene"]))
            module = "native_" + name
            manifest = {"name": module, "kind": "executable", "std": "c++20",
                        "sources": [str(out / "gen/main.cpp")],
                        "include_dirs": ["${ROOT}/core/include", "${ROOT}/gfx/include", "${ROOT}/ucl/include"],
                        "deps": ["gfx_ultra"], "cxxflags": ["-ffunction-sections", "-fdata-sections"],
                        "ldflags": ["-Wl,--gc-sections"]}
            write_atomic(out / "native.ub.json", canonical_json(manifest))
            report = {"ok": True, "stage": "emit", "profile": PROFILE, "runtime_abi": "1.0",
                      "source_sha256": passes["scene"]["source_sha256"],
                      "runtime_modules": passes["scene"]["runtime_modules"],
                      "backend": "C++ bootstrap via GCC-compatible host UBuild (not UltraCC)",
                      "web_compatibility": False}
            if not args.emit_only:
                if platform.system() != "Linux":
                    raise RuntimeError("native build/run is only verified on Linux; use --emit-only on other hosts")
                build_root = Path(args.build_root).resolve()
                result = subprocess.run([sys.executable, str(ROOT / "tools/uboot/uboot.py"),
                                         "--out", str(build_root), "--jobs", str(args.jobs),
                                         "--manifest", str(out / "native.ub.json"), "build", module])
                if result.returncode:
                    report.update(ok=False, stage="build")
                    write_atomic(out / "compile-report.json", canonical_json(report))
                    return result.returncode
                binary = out / name
                write_atomic(binary, (build_root / module / module).read_bytes())
                binary.chmod(0o755)
                report.update(stage="build", binary={"path": str(binary), "sha256": sha(binary),
                                                     "bytes": binary.stat().st_size},
                              build=json.loads((build_root / "build-report.json").read_text()))
                if args.package:
                    report["package"] = package_app(binary, passes["scene"], name, args.package)
            write_atomic(out / "compile-report.json", canonical_json(report))
    except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
        write_atomic(out / "compile-report.json", canonical_json({
            "ok": False, "stage": "build-or-package", "profile": PROFILE, "error": str(exc)}))
        print(f"ultra compile: {exc}", file=sys.stderr)
        return 1
    print(f"ultra compile: {PROFILE} {report['stage'].upper()} PASS -> {out}")
    return 0


def add_command(subparsers):
    parser = subparsers.add_parser("compile", help="compile the explicit, limited native-static language profile")
    parser.add_argument("source")
    parser.add_argument("--profile", choices=[PROFILE], required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="check the whole pipeline without writing build artifacts")
    mode.add_argument("--emit-only", action="store_true", help="emit IR and C++, without running the host compiler")
    parser.add_argument("--out", default=str(ROOT / "build/native-static"))
    parser.add_argument("--build-root", default=str(ROOT / "build"), help="UBuild runtime/action cache output root")
    parser.add_argument("--name", default="native_app")
    parser.add_argument("--width", type=int, default=640)
    parser.add_argument("--height", type=int, default=360)
    parser.add_argument("--jobs", type=int, default=min(2, os.cpu_count() or 1))
    parser.add_argument("--diagnostics", help="write structured JSON diagnostics")
    parser.add_argument("--package", help="also write a relocatable native tar.gz package after building")
    parser.set_defaults(func=command)
