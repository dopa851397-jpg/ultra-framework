#!/usr/bin/env python3
"""
UBuild — Ultra Framework independent build system.

Design goals:
  * Zero dependencies beyond Python 3 stdlib + the system C/C++ toolchain.
  * No GN, no Ninja, no CMake, no depot_tools, no gclient — by explicit requirement.
  * Declarative per-module manifests (ultra.ub.json) discovered by walking the tree.
  * Content-hash incremental rebuilds; safe parallel compilation.
  * Honest reporting: emits build plans, explains what it did, never fakes success.

usage:
  uboot.py [--root DIR] <command> [module ...] [options]

commands:
  components            list discovered modules
  graph                 print module dependency graph
  report [--json]       print the build plan (no compilation)
  build [modules...]    compile (default: all discovered modules)
  test   [modules...]   build modules of kind "test" and run them
  clean                 remove the build directory
  verify-env            check toolchain availability
  sbom [out.cdx.json]   generate a CycloneDX 1.6 SBOM (default: <root>/sbom.cdx.json)
  pack <module>         create a distributable tarball in <out>/dist/ (binary + notices + licenses)

options:
  --root DIR       Ultra Framework repository root (default: script-relative)
  --renderer DIR   my-web-renderer checkout (env ULTRA_RENDERER_ROOT overrides)
  --jobs N         parallel compile jobs (default: cpu count)
  --config NAME    release | debug (default: release)
  --out DIR        build output dir (default: <root>/build)
  --verbose        echo compiler invocations
"""
import argparse, glob, hashlib, json, os, re, shlex, shutil, subprocess, sys, time
from actions import BuildError, BuildSession, atomic_json, output_lock
from concurrent.futures import ThreadPoolExecutor

DEFAULT_CXXFLAGS_RELEASE = ["-O2", "-fvisibility=hidden"]
DEFAULT_CXXFLAGS_DEBUG   = ["-O0", "-g"]
COMMON_WARNINGS = ["-Wall", "-Wextra"]
MANIFEST = "ultra.ub.json"

def log(msg): print(f"[uboot] {msg}")
def err(msg): print(f"[uboot] ERROR: {msg}", file=sys.stderr)

def expand(path, root, renderer, manifest_dir):
    path = path.replace("${ULTRA_RENDERER_ROOT}", renderer).replace("${ROOT}", root)
    if os.path.isabs(path):
        return path
    return os.path.normpath(os.path.join(manifest_dir, path))

class Module:
    def __init__(self, path, root=None):
        self.root = root or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        self.manifest_path = path
        self.dir = os.path.dirname(path)
        with open(path) as f:
            m = json.load(f)
        self.name = m["name"]
        if not isinstance(self.name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", self.name):
            raise BuildError(f"invalid module name in {path}: {self.name!r}")
        self.kind = m.get("kind", "static_lib")   # static_lib | executable | test
        if self.kind not in ("static_lib", "executable", "test"):
            raise BuildError(f"unknown module kind: {self.kind}")
        self.std = m.get("std", "c++20")
        self.sources = m.get("sources", [])
        self.include_dirs = m.get("include_dirs", ["include"])
        self.defines = m.get("defines", [])
        self.cflags = m.get("cflags", [])
        # ${V8_ROOT} في ldflags/requires تتوسع إلى env V8_ROOT أو المسار الافتراضي
        v8_root = os.environ.get("V8_ROOT", "/home/user/ultra-prep/v8")
        framework_root = self.root
        expand_engine = lambda s: s.replace("${V8_ROOT}", v8_root).replace("${ROOT}", framework_root)
        self.cxxflags = m.get("cxxflags", [])
        self.ldflags = [expand_engine(s) for s in m.get("ldflags", [])]
        self.link = m.get("link", [])
        self.deps = m.get("deps", [])
        # requires: ملفات يجب أن توجد وإلا تُستبعد الوحدة من الاكتشاف (محركات اختيارية)
        self.requires = [expand_engine(s) for s in m.get("requires", [])]
        self.defines_env = os.environ.copy()

    def resolve_sources(self, renderer):
        if not self.sources:
            raise BuildError(f"module {self.name}: no source patterns declared")
        out = []
        for pat in self.sources:
            p = expand(pat, self.root, renderer, self.dir)
            matches = sorted(f for f in glob.glob(p) if os.path.isfile(f))
            if not matches:
                raise BuildError(f"module {self.name}: source pattern matched no files: {p}")
            out.extend(os.path.abspath(f) for f in matches)
        return list(dict.fromkeys(out))

def discover_modules(root):
    modules = {}
    for dirpath, dirnames, filenames in os.walk(root):
        # never descend into build output, VCS, or vendored third_party internals
        dirnames[:] = [d for d in dirnames if d not in ("build", ".git", "node_modules", ".cache", "out")]
        if MANIFEST in filenames:
            m = Module(os.path.join(dirpath, MANIFEST), root)
            missing_req = [r for r in m.requires if not os.path.exists(r)]
            if missing_req:
                log(f"skipping optional module {m.name}: missing {', '.join(missing_req)}")
                continue
            if m.name in modules:
                err(f"duplicate module name '{m.name}' at {dirpath} and {modules[m.name].dir}")
                sys.exit(2)
            modules[m.name] = m
    return modules

def topo_order(modules):
    order, marks = [], {}
    def visit(name):
        mark = marks.get(name, 0)
        if mark == 2: return
        if mark == 1:
            err(f"dependency cycle involving module '{name}'"); sys.exit(2)
        marks[name] = 1
        for dep in modules[name].deps:
            if dep not in modules:
                err(f"module '{name}' depends on unknown module '{dep}'"); sys.exit(2)
            visit(dep)
        marks[name] = 2
        order.append(name)
    for name in sorted(modules): visit(name)
    return order

def compiler_for(std):
    return "gcc" if std.startswith("c") and not std.startswith(("c++",)) else "g++"

def std_flag(std, cc="g++"):
    # GCC ≤10 لا يعرف '-std=c++20' (يقبل '-std=c++2a' فقط)؛ GCC ≥11 يقبل الاثنين.
    if std == "c++20":
        try:
            out = subprocess.check_output([cc, "-dumpversion"], stderr=subprocess.DEVNULL, text=True).strip()
            major = int(out.split(".")[0])
        except Exception:
            major = 999  # مترجم غير معروف — جرّب الصيغة الحديثة أولًا
        if major < 11:
            return "-std=c++2a"
    return f"-std={std}"

def file_sha1(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()

def ensure_dir(p): os.makedirs(p, exist_ok=True)

def build_module(m, modules, root, out_dir, config, jobs, renderer, verbose, session=None):
    session = session or BuildSession(root, out_dir, log, verbose)
    return session.build_module(m, modules, config, jobs, renderer,
                                expand, std_flag, artifact_path)

def artifact_path(m, mod_out):
    if m.kind in ("executable", "test"):
        return os.path.join(mod_out, m.name)
    return os.path.join(mod_out, f"lib{m.name}.a")

def cmd_components(modules):
    for name in sorted(modules):
        m = modules[name]
        print(f"  {name:28} kind={m.kind:12} deps={','.join(m.deps) or '-'}")

def cmd_graph(modules):
    for name in sorted(modules):
        for dep in modules[name].deps:
            print(f"  {name} -> {dep}")

def cmd_report(modules, root, out_dir, config, renderer, json_out=True):
    order = topo_order(modules)
    plan = {"root": root, "config": config, "modules": []}
    for name in order:
        m = modules[name]
        sources = m.resolve_sources(renderer)
        plan["modules"].append({
            "name": name, "kind": m.kind, "std": m.std,
            "sources": len(sources), "deps": m.deps,
            "source_paths": [os.path.relpath(s, root) for s in sources],
        })
    print(json.dumps(plan, indent=2))

def cmd_build(modules, names, root, out_dir, config, jobs, renderer, verbose):
    order = topo_order(modules)
    wanted = set(names) if names else set(order)
    for name in sorted(wanted):
        if name not in modules:
            err(f"unknown module: {name}"); sys.exit(2)
    build_set = set()
    def add_with_deps(n):
        if n in build_set: return
        for d in modules[n].deps: add_with_deps(d)
        build_set.add(n)
    for n in wanted: add_with_deps(n)
    results = {}
    session = BuildSession(root, out_dir, log, verbose)
    start = time.monotonic()
    with output_lock(out_dir):
        try:
            for name in order:
                if name in build_set:
                    artifact, ok = build_module(modules[name], modules, root, out_dir, config, jobs, renderer, verbose, session)
                    results[name] = {"ok": ok, "artifact": artifact}
        except (BuildError, OSError) as exc:
            err(str(exc))
            atomic_json(os.path.join(out_dir, "build-report.json"), {
                "ok": False, "modules": session.modules, "error": str(exc),
                "duration_s": round(time.monotonic() - start, 6)})
            return 1
        atomic_json(os.path.join(out_dir, "build-report.json"), {
            "ok": True, "modules": session.modules, "config": config, "jobs": jobs,
            "duration_s": round(time.monotonic() - start, 6)})
    log(f"build OK ({len(results)} module(s))")
    return 0


def cmd_test(modules, names, root, out_dir, config, jobs, renderer, verbose,
             timeout=60.0, fail_on_skip=False):
    targets = [n for n in topo_order(modules)
               if modules[n].kind == "test" and (not names or n in names)]
    invalid = [n for n in names if n not in modules or modules[n].kind != "test"]
    if invalid or not targets:
        err("test requires actual test modules; invalid/empty selection: " + ", ".join(invalid))
        return 2
    rc = cmd_build(modules, targets, root, out_dir, config, jobs, renderer, verbose)
    if rc != 0: return rc
    report = {"tests": [], "passed": 0, "partial": 0, "skipped": 0, "failed": 0}
    for name in targets:
        binary = artifact_path(modules[name], os.path.join(out_dir, name))
        start = time.monotonic()
        env = dict(os.environ, ULTRA_RENDERER_ROOT=renderer)
        # Separate process group allows timeout cleanup of fixture grandchildren.
        process = subprocess.Popen([binary], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True, cwd=root, env=env, start_new_session=True)
        timed_out = False
        stacks = ""
        try:
            stdout, stderr = process.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            import signal
            timed_out = True
            # A hang is only diagnosable with the thread stacks: ask gdb for them
            # before the process group is destroyed (best effort, never fatal).
            gdb = shutil.which("gdb")
            if gdb:
                try:
                    dump = subprocess.run(
                        [gdb, "-p", str(process.pid), "-batch", "-nx",
                         "-ex", "set pagination off", "-ex", "thread apply all bt 24"],
                        capture_output=True, text=True, timeout=90)
                    stacks = dump.stdout.strip()
                except Exception as error:  # gdb missing, refused, or too slow
                    stacks = f"(no stack dump: {error})"
            os.killpg(process.pid, signal.SIGKILL)
            stdout, stderr = process.communicate()
        exit_code = process.returncode
        skip_reasons = [line for line in (stdout + "\n" + stderr).splitlines()
                        if re.search(r"\bSKIP(?:PED)?\b", line)]
        status = ("TIMEOUT" if timed_out else "SKIP" if exit_code == 77 else
                  "FAIL" if exit_code != 0 else "PARTIAL" if skip_reasons else "PASS")
        bucket = {"PASS": "passed", "PARTIAL": "partial", "SKIP": "skipped",
                  "FAIL": "failed", "TIMEOUT": "failed"}[status]
        report[bucket] += 1
        report["tests"].append({"name": name, "ok": status == "PASS", "status": status,
                                "exit": exit_code, "skip_reasons": skip_reasons,
                                "stdout_tail": stdout.strip().splitlines()[-10:],
                                "stderr_tail": stderr.strip().splitlines()[-10:],
                                "timeout_stacks": stacks[-20000:],
                                "duration_s": round(time.monotonic() - start, 3)})
        log(f"test {name}: {status}")
        if verbose or status != "PASS":
            print(stdout); print(stderr, file=sys.stderr)
            if stacks:
                print("--- thread stacks at timeout (gdb) ---")
                print(stacks[-20000:])
    atomic_json(os.path.join(out_dir, "test-report.json"), report)
    log(f"tests: {report['passed']} passed, {report['partial']} partial, "
        f"{report['skipped']} skipped, {report['failed']} failed -> {out_dir}/test-report.json")
    if report["failed"] or (fail_on_skip and (report["skipped"] or report["partial"])):
        return 1
    return 0 if report["passed"] + report["partial"] else 77

def cmd_sbom(modules, root, out_path):
    """CycloneDX 1.6 JSON — SBOM مولّد من الرسم الفعلي للوحدات + اعتماديات third_party.

    لا يخترع مكوّنات: كل مدخل إما وحدة Ultra مكتشفة، أو third_party blob معروف الترخيص،
    أو اعتماديات نظامOS مذكورة بترخيصها (لا إصدار لأنها من المضيف)."""
    import json as _json, datetime

    def renderer_root():
        return os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer")

    version = "0.1.0"
    vpath = os.path.join(root, "core/include/ultra/version.hpp")
    try:
        vt = open(vpath).read()
        if "ULTRA_VERSION_STRING" in vt:
            version = vt.split('"')[1]
    except OSError:
        pass

    renderer = renderer_root()
    components = []
    for name in sorted(modules):     # وحدات Ultra الداخلية — ترخيص Ultra غير محدد (قرار منتج)
        m = modules[name]
        components.append({
            "type": "library",
            "bom-ref": f"ultra:{name}",
            "group": "ultra-framework",
            "name": name,
            "version": version,
            "scope": "required" if m.kind != "test" else "excluded",
            "licenses": [{"license": {"name": "NOASSERTION (Ultra Framework — in-repo, license not selected)"}}],
            "properties": [{"name": "uboot:kind", "value": m.kind}],
        })
    third_party_meta = {
        "quickjs": ("QuickJS JavaScript engine 2024-01-13", "2024-01-13", ["MIT"],
                    "https://bellard.org/quickjs/quickjs-2024-01-13.tar.xz"),
    }
    for name, (desc, ver, lics, src) in sorted(third_party_meta.items()):
        lic_entries = [{"license": {"id" if l.upper() in ("MIT", "APACHE-2.0", "BSD-2-CLAUSE", "BSD-3-CLAUSE", "ISC") else "name": l}} for l in lics]
        components.append({
            "type": "library",
            "bom-ref": f"third_party:{name}",
            "name": name,
            "version": ver,
            "scope": "required",
            "licenses": lic_entries,
            "externalReferences": [{"type": "distribution", "url": src}],
            "description": desc,
        })
    if os.path.isdir(os.path.join(renderer, "icu")):
        components.append({
            "type": "library",
            "bom-ref": "icu:icu4c",
            "name": "icu4c",
            "version": "78.2",
            "scope": "required",
            "licenses": [{"license": {"name": "UNICODE LICENSE V3"}}],
            "externalReferences": [{"type": "website", "url": "https://icu.unicode.org/"}],
            "description": "ICU — static-linked from my-web-renderer checkout (icu/), data via icudtl.dat",
            "properties": [{"name": "ultra:source", "value": f"{renderer}/icu"}],
        })
    sys_deps = [
        ("libX11", "MIT/X11", "https://gitlab.freedesktop.org/xorg/lib/libx11"),
        ("libxcb", "MIT/X11", "https://gitlab.freedesktop.org/xorg/lib/libxcb"),
        ("libvulkan + lavapipe (lvp)", "MIT", "https://gitlab.freedesktop.org/mesa/mesa"),
    ]
    for name, lic, src in sys_deps:
        components.append({
            "type": "library",
            "bom-ref": "system:" + name,
            "name": name,
            "scope": "required",
            "licenses": [{"license": {"name": lic}}],
            "externalReferences": [{"type": "website", "url": src}],
            "description": "Provided by the host OS/driver — not redistributed by Ultra",
        })

    bom = {
        "bomFormat": "CycloneDX",
        "specVersion": "1.6",
        "serialNumber": "urn:uuid:ultra-framework-sbom-1",
        "version": 1,
        "metadata": {
            "timestamp": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "tools": [{"vendor": "ultra-framework", "name": "uboot sbom", "version": "1.0"}],
            "component": {
                "type": "application",
                "bom-ref": "ultra:ultra-framework",
                "group": "ultra-framework",
                "name": "ultra-framework",
                "version": version,
                "licenses": [{"license": {"name": "NOASSERTION (Ultra Framework — in-repo, license not selected)"}}],
            },
        },
        "components": components,
    }
    with open(out_path, "w") as f:
        _json.dump(bom, f, indent=2, ensure_ascii=False)
    log(f"SBOM written: {out_path} ({len(components)} components)")
    return 0


def cmd_pack(modules, names, root, out_dir, config, renderer):
    """حزمة توزيع (tar.gz) لوحدة executable واحدة: bin/ + licenses/ + manifest.json."""
    import json as _json, tarfile, datetime, platform
    if len(names) != 1:
        err("pack requires exactly one executable module name"); return 2
    name = names[0]
    if name not in modules:
        err(f"unknown module '{name}'"); return 2
    m = modules[name]
    if m.kind != "executable":
        err(f"module '{name}' is kind={m.kind} — only executable modules can be packed"); return 2
    binary = os.path.join(out_dir, name, name)
    if not os.path.isfile(binary):
        err(f"binary not built: {binary} — run 'uboot build {name}' first"); return 2

    version = "0.1.0"
    vpath = os.path.join(root, "core/include/ultra/version.hpp")
    try:
        vt = open(vpath).read()
        version = vt.split('ULTRA_VERSION_STRING "')[1].split('"')[0]
    except (OSError, IndexError):
        pass

    dist_dir = os.path.join(out_dir, "dist")
    os.makedirs(dist_dir, exist_ok=True)
    arch = platform.machine()
    pkg = f"{name}-{version}-linux-{arch}"
    out_path = os.path.join(dist_dir, pkg + ".tar.gz")

    notices = os.path.join(root, "THIRD-PARTY-NOTICES.md")
    license_files = []
    third_party = os.path.join(root, "third_party")
    for dirpath, _dirs, files in os.walk(third_party):
        for f in files:
            if f.upper().startswith(("LICENSE", "COPYING", "NOTICE")):
                license_files.append(os.path.join(dirpath, f))

    manifest = {
        "package": pkg,
        "module": name,
        "version": version,
        "config": config,
        "platform": "linux",
        "arch": arch,
        "built_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "sbom": "sbom.cdx.json (run 'uboot sbom' at repo root)",
        "licenses": "THIRD-PARTY-NOTICES.md (Ultra itself: NOASSERTION — license not selected)",
    }
    mpath = os.path.join(dist_dir, "manifest.json")
    with open(mpath, "w") as f:
        _json.dump(manifest, f, indent=2, ensure_ascii=False)
    with tarfile.open(out_path, "w:gz") as tar:
        tar.add(binary, arcname=f"{pkg}/bin/{name}")
        if os.path.isfile(notices):
            tar.add(notices, arcname=f"{pkg}/THIRD-PARTY-NOTICES.md")
        for lic in license_files:
            rel = os.path.relpath(lic, root)
            tar.add(lic, arcname=f"{pkg}/licenses/{rel}")
        tar.add(mpath, arcname=f"{pkg}/manifest.json")
    os.remove(mpath)
    size = os.path.getsize(out_path)
    log(f"packed {out_path} ({size} bytes)")
    return 0


def cmd_verify_env():
    ok = True
    for tool in ("g++", "gcc", "ar", "ranlib"):
        path = shutil.which(tool)
        print(f"  {tool:10} {path or 'MISSING'}")
        ok = ok and bool(path)
    try:
        out = subprocess.run(["g++", "-dumpversion"], capture_output=True, text=True).stdout.strip()
        print(f"  g++ version: {out}")
    except Exception as e:
        err(str(e)); ok = False
    if not shutil.which("cmake"): log("cmake: not required (UBuild does not use it)")
    sys.exit(0 if ok else 1)

def main():
    ap = argparse.ArgumentParser(description="UBuild — Ultra Framework build system")
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
    ap.add_argument("--renderer", default=os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer"))
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--config", default="release", choices=["release", "debug"])
    ap.add_argument("--out", default=None)
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--manifest", action="append", default=[], help="additional generated manifest outside discovery tree")
    ap.add_argument("--test-timeout", type=float, default=60.0, help="per-suite seconds, including fixture cleanup")
    ap.add_argument("--fail-on-skip", action="store_true")
    ap.add_argument("command", choices=["components", "graph", "report", "build", "test", "clean", "verify-env", "sbom", "pack"])
    ap.add_argument("modules", nargs="*")
    args = ap.parse_args()

    if not (0 < args.test_timeout <= 86400):
        ap.error("--test-timeout must be positive and at most 86400 seconds")
    if args.jobs < 1:
        ap.error("--jobs must be at least 1")
    root = os.path.abspath(args.root)
    renderer = os.path.abspath(args.renderer)
    out_dir = os.path.abspath(args.out or os.path.join(root, "build"))

    if args.command == "verify-env": return cmd_verify_env()
    if args.command == "clean":
        shutil.rmtree(out_dir, ignore_errors=True); log(f"removed {out_dir}"); return 0

    modules = discover_modules(root)
    for path in args.manifest:
        m = Module(os.path.abspath(path), root)
        if m.name in modules:
            raise BuildError(f"additional manifest duplicates module: {m.name}")
        if any(not os.path.exists(r) for r in m.requires):
            raise BuildError(f"additional module has missing requirements: {m.name}")
        modules[m.name] = m
    if not modules:
        err(f"no modules (ultra.ub.json) found under {root}"); return 2

    if args.command == "components": return cmd_components(modules)
    if args.command == "graph": return cmd_graph(modules)
    if args.command == "report": return cmd_report(modules, root, out_dir, args.config, renderer)
    if args.command == "build": return cmd_build(modules, args.modules, root, out_dir, args.config, args.jobs, renderer, args.verbose)
    if args.command == "test": return cmd_test(modules, args.modules, root, out_dir, args.config, args.jobs, renderer, args.verbose, args.test_timeout, args.fail_on_skip)
    if args.command == "sbom": return cmd_sbom(modules, root, args.modules[0] if args.modules else os.path.join(root, "sbom.cdx.json"))
    if args.command == "pack": return cmd_pack(modules, args.modules, root, out_dir, args.config, renderer)

if __name__ == "__main__":
    try:
        sys.exit(main() or 0)
    except (BuildError, OSError, ValueError, KeyError) as exc:
        err(str(exc))
        sys.exit(2)
