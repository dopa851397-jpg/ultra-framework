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
import argparse, glob, hashlib, json, os, shlex, shutil, subprocess, sys, time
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
    def __init__(self, path):
        self.manifest_path = path
        self.dir = os.path.dirname(path)
        with open(path) as f:
            m = json.load(f)
        self.name = m["name"]
        self.kind = m.get("kind", "static_lib")   # static_lib | executable | test
        self.std = m.get("std", "c++20")
        self.sources = m.get("sources", [])
        self.include_dirs = m.get("include_dirs", ["include"])
        self.defines = m.get("defines", [])
        self.cflags = m.get("cflags", [])
        # ${V8_ROOT} في ldflags/requires تتوسع إلى env V8_ROOT أو المسار الافتراضي
        v8_root = os.environ.get("V8_ROOT", "/home/user/ultra-prep/v8")
        framework_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        expand_engine = lambda s: s.replace("${V8_ROOT}", v8_root).replace("${ROOT}", framework_root)
        self.cxxflags = m.get("cxxflags", [])
        self.ldflags = [expand_engine(s) for s in m.get("ldflags", [])]
        self.link = m.get("link", [])
        self.deps = m.get("deps", [])
        # requires: ملفات يجب أن توجد وإلا تُستبعد الوحدة من الاكتشاف (محركات اختيارية)
        self.requires = [expand_engine(s) for s in m.get("requires", [])]
        self.defines_env = os.environ.copy()

    def resolve_sources(self, renderer):
        out = []
        for pat in self.sources:
            p = pat.replace("${ULTRA_RENDERER_ROOT}", renderer).replace("${ROOT}", os.path.dirname(self.dir))
            if not os.path.isabs(p):
                p = os.path.join(self.dir, p)
            matches = glob.glob(p)
            out.extend(sorted(matches))
        # de-duplicate while preserving order
        seen, unique = set(), []
        for f in out:
            if f not in seen:
                seen.add(f); unique.append(f)
        return unique

def discover_modules(root):
    modules = {}
    for dirpath, dirnames, filenames in os.walk(root):
        # never descend into build output, VCS, or vendored third_party internals
        dirnames[:] = [d for d in dirnames if d not in ("build", ".git", "node_modules", ".cache", "out")]
        if MANIFEST in filenames:
            m = Module(os.path.join(dirpath, MANIFEST))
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

def module_stamp(m, modules, config, renderer, _memo=None):
    # Content-hash of everything that can change this module's artifact:
    # manifest, sources, flags — AND the full transitive dependency stamps,
    # so rebuilding a dependency invalidates dependents (correct incremental builds).
    if _memo is None:
        _memo = {}
    if m.name in _memo:
        return _memo[m.name]
    sources = m.resolve_sources(renderer)
    h = hashlib.sha1()
    parts = [m.name, m.kind, m.std, config] + m.defines + m.cflags + m.cxxflags \
            + m.ldflags + m.link + m.include_dirs + m.deps + [file_sha1(m.manifest_path)]
    h.update("\0".join(parts).encode())
    for src in sources:
        h.update(src.encode()); h.update(file_sha1(src).encode())
    dep_stamps = [module_stamp(modules[d], modules, config, renderer, _memo) for d in m.deps]
    h.update("\0".join(dep_stamps).encode())
    _memo[m.name] = h.hexdigest()
    return _memo[m.name]

def ensure_dir(p): os.makedirs(p, exist_ok=True)

def build_module(m, modules, root, out_dir, config, jobs, renderer, verbose):
    mod_out = os.path.join(out_dir, m.name)
    ensure_dir(mod_out)
    sources = m.resolve_sources(renderer)
    missing = [s for s in sources if not os.path.exists(s)]
    if missing:
        err(f"module {m.name}: missing sources (after glob): {missing[:5]}")
        return None, False
    stamp = module_stamp(m, modules, config, renderer)
    stamp_file = os.path.join(mod_out, ".stamp")

    if os.path.exists(stamp_file):
        with open(stamp_file) as f:
            if f.read().strip() == stamp:
                log(f"{m.name}: up to date")
                artifact = artifact_path(m, mod_out)
                return artifact, True

    base_cxxflags = DEFAULT_CXXFLAGS_RELEASE if config == "release" else DEFAULT_CXXFLAGS_DEBUG
    inc_flags = []
    for d in m.include_dirs:
        inc = expand(d, root, renderer, m.dir)
        inc_flags.append(f"-I{inc}")
    # UCL lives in a fixed sibling path; allow ${ROOT}/ucl includes via include_dirs anyway.
    def_flags = [f"-D{d}" for d in m.defines]
    compile_ok = True
    objects = []

    def compile_one(src):
        obj = os.path.join(mod_out, os.path.basename(src) + ".o")
        is_c = src.endswith(".c")
        cc = "gcc" if is_c else "g++"
        cmd = [cc, std_flag(m.std if not is_c else ("c11" if m.std.startswith("c++") else m.std), cc), *COMMON_WARNINGS]
        cmd += (m.cflags if is_c else []) + m.cxxflags + base_cxxflags
        cmd += def_flags + inc_flags + ["-c", src, "-o", obj]
        if verbose: log("    " + " ".join(shlex.quote(c) for c in cmd))
        res = subprocess.run(cmd, capture_output=True, text=True)
        return obj, res.returncode, src, res.stderr

    log(f"{m.name}: compiling {len(sources)} file(s) with {jobs} job(s) ({config})")
    t0 = time.time()
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(compile_one, sources))
    errors = 0
    for obj, rc, src, stderr in results:
        if rc != 0:
            errors += 1
            if errors <= 5:
                err(f"compile failed: {src}\n{stderr}")
        else:
            objects.append(obj)
    if errors:
        err(f"{m.name}: {errors}/{len(sources)} file(s) failed to compile")
        return None, False

    # link step
    if m.kind in ("executable", "test"):
        bin_path = os.path.join(mod_out, m.name)
        cmd = ["g++"] + objects
        # transitive dependency closure, most-dependent first (correct static link order)
        closure, seen = [], set()
        def add_closure(n):
            for d in modules[n].deps:
                if d in seen: continue
                seen.add(d)
                add_closure(d)
                closure.append(d)
        add_closure(m.name)
        for dep in reversed(closure):
            cmd.append(artifact_path(modules[dep], os.path.join(out_dir, dep)))
        cmd += m.ldflags + [f"-l{l}" for l in m.link] + ["-o", bin_path]
        if verbose: log("    " + " ".join(shlex.quote(c) for c in cmd))
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            err(f"{m.name}: link failed\n{res.stderr}"); return None, False
        artifact = bin_path
    else:
        lib_path = os.path.join(mod_out, f"lib{m.name}.a")
        cmd = ["ar", "rcs", lib_path] + objects
        if verbose: log("    " + " ".join(shlex.quote(c) for c in cmd))
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            err(f"{m.name}: ar failed\n{res.stderr}"); return None, False
        # ranlib for index
        subprocess.run(["ranlib", lib_path], check=False)
        artifact = lib_path

    with open(stamp_file, "w") as f:
        f.write(stamp + "\n")
    log(f"{m.name}: built {os.path.relpath(artifact, root)} in {time.time()-t0:.1f}s")
    return artifact, True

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
    for name in order:
        if name in build_set:
            artifact, ok = build_module(modules[name], modules, root, out_dir, config, jobs, renderer, verbose)
            results[name] = {"ok": ok, "artifact": artifact}
            if not ok:
                err(f"build failed at module '{name}'")
                sys.exit(1)
    ok = all(r["ok"] for r in results.values())
    log(f"build {'OK' if ok else 'FAILED'} ({len(results)} module(s))")
    return 0

def cmd_test(modules, names, root, out_dir, config, jobs, renderer, verbose):
    # Build everything first (tests depend on libs).
    rc = cmd_build(modules, names, root, out_dir, config, jobs, renderer, verbose)
    if rc != 0: return rc
    targets = [n for n in topo_order(modules)
               if modules[n].kind == "test" and (not names or n in names)]
    report = {"tests": [], "passed": 0, "failed": 0}
    for name in targets:
        binary = artifact_path(modules[name], os.path.join(out_dir, name))
        t0 = time.time()
        env = os.environ.copy()
        env["ULTRA_RENDERER_ROOT"] = renderer
        res = subprocess.run([binary], capture_output=True, text=True, env=env)
        ok = res.returncode == 0
        report["tests"].append({"name": name, "ok": ok, "exit": res.returncode,
                                "stdout_tail": res.stdout.strip().splitlines()[-5:],
                                "stderr_tail": res.stderr.strip().splitlines()[-5:],
                                "duration_s": round(time.time() - t0, 2)})
        report["passed" if ok else "failed"] += 1
        log(f"test {name}: {'PASS' if ok else 'FAIL (exit %d)' % res.returncode}")
        if verbose or not ok:
            print(res.stdout); print(res.stderr, file=sys.stderr)
    ensure_dir(out_dir)
    with open(os.path.join(out_dir, "test-report.json"), "w") as f:
        json.dump(report, f, indent=2)
    log(f"tests: {report['passed']} passed, {report['failed']} failed -> {os.path.join(out_dir, 'test-report.json')}")
    return 0 if report["failed"] == 0 else 1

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
    ap.add_argument("command", choices=["components", "graph", "report", "build", "test", "clean", "verify-env", "sbom", "pack"])
    ap.add_argument("modules", nargs="*")
    args = ap.parse_args()

    root = os.path.abspath(args.root)
    renderer = os.path.abspath(args.renderer)
    out_dir = args.out or os.path.join(root, "build")

    if args.command == "verify-env": return cmd_verify_env()
    if args.command == "clean":
        shutil.rmtree(out_dir, ignore_errors=True); log(f"removed {out_dir}"); return 0

    modules = discover_modules(root)
    if not modules:
        err(f"no modules (ultra.ub.json) found under {root}"); return 2

    if args.command == "components": return cmd_components(modules)
    if args.command == "graph": return cmd_graph(modules)
    if args.command == "report": return cmd_report(modules, root, out_dir, args.config, renderer)
    if args.command == "build": return cmd_build(modules, args.modules, root, out_dir, args.config, args.jobs, renderer, args.verbose)
    if args.command == "test": return cmd_test(modules, args.modules, root, out_dir, args.config, args.jobs, renderer, args.verbose)
    if args.command == "sbom": return cmd_sbom(modules, root, args.modules[0] if args.modules else os.path.join(root, "sbom.cdx.json"))
    if args.command == "pack": return cmd_pack(modules, args.modules, root, out_dir, args.config, renderer)

if __name__ == "__main__":
    sys.exit(main() or 0)
