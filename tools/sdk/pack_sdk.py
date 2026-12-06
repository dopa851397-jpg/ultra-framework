#!/usr/bin/env python3
# Ultra SDK packer — يبني حزمة SDK رسمية من كود المصدر عبر UBuild نفسه (لا نسخ مكررة).
#
# Crystal-clear contract:
#   * الوحدات تُعاد ترجمتها بنفس الأعلام لكن -fvisibility=default -fPIC (نفس نمط Library Mode).
#   * الناتج: ultra-sdk-<runtime_version>-<platform>-<arch>.tar.gz + .sha256
#   * sdk.json يحتوي: sdk_format، الإصدارات الفعلية للمكونات (QuickJS/ICU — لا Blink/V8)،
#     بصمات sha256 لكل ملف، متطلبات النظام، الروابط، الـ profiles.
#   * Blink/V8: NOT_INCLUDED — صراحة في الـ manifest نفسه.
#
# الاستخدام:
#   ULTRA_RENDERER_ROOT=... python3 tools/sdk/pack_sdk.py --out-dir sdk-dist
import argparse, hashlib, json, os, platform, re, shutil, subprocess, sys, tarfile, time, gzip, shlex
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UBOOT = ROOT / "tools" / "uboot" / "uboot.py"
sys.path.insert(0, str(UBOOT.parent))
import uboot as ub  # noqa: E402  (إعادة استخدام اكتشاف الوحدات وترتيب التبعيات — لا نكرره)

ICU_MAGIC = b"\xda\x27"   # icudtl.dat magic at bytes 2..3 (كما يفحصه hello_ultra)
ICU_VERSION_STRING = "78.2"
QUICKJS_VERSION_STRING = "2024-01-13"

# Public SDK flavor contract. Optional V8 belongs to the separate engine SDK.
# New repository libraries are NOT automatically shipped or represented as built.
SDK_ROOT_MODULES = ("gfx_ultra", "webrt_ultra", "upal_ultra", "gfxvulkan_ultra", "icu_ultra")


def sdk_module_closure(modules):
    selected = set()
    def add(name):
        if name in selected: return
        if name not in modules: raise ValueError("required SDK module missing: " + name)
        if modules[name].kind != "static_lib": raise ValueError("SDK closure requires static library: " + name)
        selected.add(name)
        for dependency in modules[name].deps: add(dependency)
    for name in SDK_ROOT_MODULES: add(name)
    return ub.topo_order({name: modules[name] for name in selected})


def link_shared(objects, destination, link_union):
    command = shlex.split(os.environ.get("CXX", "g++"))
    return subprocess.run(command + ["-shared", "-Wl,-z,defs", "-Wl,-soname,libultra_runtime.so", "-o", str(destination)]
                          + list(map(str, objects)) + ["-l" + lib for lib in link_union]
                          + ["-ldl", "-lpthread", "-lm"], capture_output=True, text=True)

def log(msg): print(f"[pack-sdk] {msg}")
def die(msg, code=2): print(f"[pack-sdk] ERROR: {msg}", file=sys.stderr); sys.exit(code)

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def runtime_version():
    src = (ROOT / "core" / "include" / "ultra" / "version.hpp").read_text(encoding="utf-8")
    m = re.search(r'#define\s+ULTRA_VERSION_STRING\s+"([^"]+)"', src)
    if not m: die("ULTRA_VERSION_STRING not found in version.hpp")
    return m.group(1)

def platform_tag():
    s = platform.system().lower()
    if s != "linux":
        die(f"SDK packaging for '{s}' is BLOCKED on this host — only linux is buildable here. "
            f"Windows/macOS/Android/iOS require their toolchains + test labs (see docs/platforms/PLATFORM-STATUS.md).")
    return "linux"

def arch_tag():
    m = platform.machine().lower()
    return {"x86_64": "x64", "aarch64": "arm64"}.get(m, m)

def collect_headers(dst_include):
    """انسخ الرؤوس العامة فقط — لا رؤوس محرك داخلية (quickjs.h لا يُشحن)."""
    pairs = [
        ("core/include/ultra", "ultra"),
        ("gfx/include/ultra/gfx", "ultra/gfx"),
        ("js/include/ultra/js", "ultra/js"),
        ("net/include/ultra/net", "ultra/net"),
        ("webrt/include/ultra/webrt", "ultra/webrt"),
        ("upal/include/ultra/upal", "ultra/upal"),
        ("gfxvulkan/include/ultra/gfxvulkan", "ultra/gfxvulkan"),
        ("ucl/include/ucl", "ucl"),
    ]
    count = 0
    for src_rel, dst_rel in pairs:
        src = ROOT / src_rel
        if not src.is_dir():
            die(f"missing public header dir: {src}")
        dst = dst_include / dst_rel
        dst.mkdir(parents=True, exist_ok=True)
        for f in sorted(src.rglob("*")):
            if f.is_file():
                (dst / f.relative_to(src)).parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(f, dst / f.relative_to(src))
                count += 1
    return count

def compile_objects(renderer, config, obj_dir, parallel_jobs):
    modules = ub.discover_modules(str(ROOT))
    lib_names = sdk_module_closure(modules)
    log(f"static_lib modules: {', '.join(lib_names)}")
    obj_dir = Path(obj_dir); obj_dir.mkdir(parents=True, exist_ok=True)
    link_union, seen = [], set()
    jobs = []
    for n in lib_names:
        m = modules[n]
        for l in m.link:
            if l not in seen: seen.add(l); link_union.append(l)
        cxx = [f for f in m.cxxflags if f != "-fvisibility=hidden"] + ["-fvisibility=default"]
        cc_ = [f for f in m.cflags if f != "-fvisibility=hidden"] + ["-fvisibility=default"]
        inc = [f"-I{ub.expand(d, str(ROOT), renderer, m.dir)}" for d in m.include_dirs]
        defs = [f"-D{d}" for d in m.defines]
        opt = ["-O2"] if config == "release" else ["-O0", "-g"]
        for src in m.resolve_sources(renderer):
            obj = obj_dir / (n + "_" + Path(src).stem + "_" + hashlib.sha256(os.path.relpath(src, ROOT).encode()).hexdigest()[:20] + ".o")
            if src.endswith(".c"):
                tool = shlex.split(os.environ.get("CC", "gcc"))
                cmd = [*tool, ub.std_flag("c11", tool[0]), *ub.COMMON_WARNINGS, *cc_, *opt, "-fPIC", *defs, *inc, "-c", src, "-o", str(obj)]
            else:
                tool = shlex.split(os.environ.get("CXX", "g++"))
                cmd = [*tool, ub.std_flag(m.std, tool[0]), *ub.COMMON_WARNINGS, *cxx, *opt, "-fPIC", *defs, *inc, "-c", src, "-o", str(obj)]
            jobs.append((n, src, obj, cmd))
    log(f"compiling {len(jobs)} object(s) (-fvisibility=default -fPIC) ...")
    t0 = time.time()
    failures = 0
    objects = []
    with ThreadPoolExecutor(max_workers=parallel_jobs) as pool:
        for n, src, obj, rc, stderr in _run_jobs(pool, jobs):
            if rc != 0:
                failures += 1
                if failures <= 3: print(f"[pack-sdk] compile failed: {src}\n{stderr}", file=sys.stderr)
            else:
                objects.append(str(obj))
    if failures: die(f"{failures} object(s) failed to compile")
    log(f"compiled {len(objects)} object(s) in {time.time()-t0:.1f}s")
    return objects, link_union, lib_names

def _run_jobs(pool, jobs):
    def run(job):
        n, src, obj, cmd = job
        r = subprocess.run(cmd, capture_output=True, text=True)
        return (n, src, obj, r.returncode, r.stderr)
    return pool.map(run, jobs)

def main():
    ap = argparse.ArgumentParser(description="Build an Ultra SDK package from source (Linux only)")
    ap.add_argument("--out-dir", default=str(ROOT / "sdk-dist"))
    ap.add_argument("--obj-dir", default=None, help="override object cache dir (default: <out>/tmp-obj)")
    ap.add_argument("--config", default="release", choices=["release", "debug"])
    ap.add_argument("--jobs", type=int, default=min(2, os.cpu_count() or 1))
    ap.add_argument("--prefix", default="/usr/local", help="prefix baked into libultra_runtime.pc / cmake config (default /usr/local)")
    ap.add_argument("--renderer", default=os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer"))
    args = ap.parse_args()
    if args.jobs < 1: die("--jobs must be positive")
    out_dir = Path(args.out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    args.obj_dir = args.obj_dir or str(out_dir / "tmp-obj")

    plat, arch = platform_tag(), arch_tag()
    ver = runtime_version()
    sdk_id = f"ultra-sdk-{ver}-{plat}-{arch}"
    stage = out_dir / sdk_id
    if stage.exists(): shutil.rmtree(stage)
    (stage / "lib" / "cmake").mkdir(parents=True)
    (stage / "share" / "ultra").mkdir(parents=True)
    (stage / "include").mkdir(parents=True)

    # 1) المكتبات من المصادر الحالية (إعادة استخدام كاملة لنمط UBuild)
    objects, link_union, module_names = compile_objects(args.renderer, args.config, args.obj_dir, args.jobs)
    so = stage / "lib" / "libultra_runtime.so"
    r = link_shared(objects, so, link_union)
    if r.returncode != 0: die(f"shared link failed:\n{r.stderr}")
    a = stage / "lib" / "libultra_runtime.a"
    r = subprocess.run(shlex.split(os.environ.get("AR", "ar")) + ["rcsD", str(a)] + objects, capture_output=True, text=True)
    if r.returncode != 0: die(f"static archive failed:\n{r.stderr}")
    log(f"libultra_runtime.so = {so.stat().st_size:,} B ; libultra_runtime.a = {a.stat().st_size:,} B")

    # 2) الرؤوس العامة
    hcount = collect_headers(stage / "include")
    log(f"headers staged: {hcount} files")

    # 3) ICU data (نقطة تشغيل ICU في التطبيقات — 10.8MB، تُشحن داخل SDK)
    icu_src = Path(args.renderer) / "icu" / "common" / "icudtl.dat"
    if not icu_src.is_file(): die(f"icudtl.dat not found at {icu_src} (set ULTRA_RENDERER_ROOT)")
    with icu_src.open("rb") as stream:
        head = stream.read(4)
    if head[2:4] != ICU_MAGIC: die(f"icudtl.dat magic mismatch at {icu_src} — refusing to ship corrupt ICU data")
    icu_dst = stage / "share" / "ultra" / "icudtl.dat"
    shutil.copy2(icu_src, icu_dst)

    # 4) pkg-config + CMake config (relocatable عبر RELATIVE_PATH)
    (stage / "lib" / "libultra_runtime.pc").write_text(
        f"prefix={args.prefix}\nlibdir=${{prefix}}/lib\nincludedir=${{prefix}}/include\n\n"
        f"Name: libultra_runtime\nDescription: Ultra Native Application Runtime (SDK)\nVersion: {ver}\n"
        f"Libs: -L${{libdir}} -lultra_runtime {'-l' + ' -l'.join(link_union)} -ldl -lpthread -lm\n"
        f"Cflags: -I${{includedir}}\n")
    (stage / "lib" / "cmake" / "UltraConfig.cmake").write_text(f"""# UltraConfig.cmake — relocatable (paths relative to this file)
get_filename_component(_ultra_prefix "${{CMAKE_CURRENT_LIST_FILE}}" PATH)
get_filename_component(_ultra_prefix "${{_ultra_prefix}}" PATH)   # strip /cmake
get_filename_component(_ultra_prefix "${{_ultra_prefix}}" PATH)   # strip /lib
set(ULTRA_INCLUDE_DIR "${{_ultra_prefix}}/include")
set(ULTRA_LIBRARY_DIR "${{_ultra_prefix}}/lib")
set(ULTRA_ICU_DAT "${{_ultra_prefix}}/share/ultra/icudtl.dat")
set(ULTRA_RUNTIME_VERSION "{ver}")
add_library(ultra::runtime SHARED IMPORTED)
set_target_properties(ultra::runtime PROPERTIES
  IMPORTED_LOCATION "${{ULTRA_LIBRARY_DIR}}/libultra_runtime.so"
  INTERFACE_INCLUDE_DIRECTORIES "${{ULTRA_INCLUDE_DIR}}"
  INTERFACE_LINK_LIBRARIES "{';'.join('-l' + l for l in link_union)};-ldl;-lpthread;-lm")
add_library(ultra::runtime_static STATIC IMPORTED)
set_target_properties(ultra::runtime_static PROPERTIES
  IMPORTED_LOCATION "${{ULTRA_LIBRARY_DIR}}/libultra_runtime.a"
  INTERFACE_INCLUDE_DIRECTORIES "${{ULTRA_INCLUDE_DIR}}")
set(Ultra_FOUND TRUE)
""")
    (stage / "lib" / "cmake" / "UltraConfigVersion.cmake").write_text(f"""set(PACKAGE_VERSION "{ver}")
if(PACKAGE_FIND_VERSION VERSION_GREATER PACKAGE_VERSION)
  set(PACKAGE_VERSION_COMPATIBLE FALSE)
else()
  set(PACKAGE_VERSION_COMPATIBLE TRUE)
  if(PACKAGE_FIND_VERSION VERSION_EQUAL PACKAGE_VERSION)
    set(PACKAGE_VERSION_EXACT TRUE)
  endif()
endif()
""")

    # 5) ترخيص + ملاحظات طرف ثالث
    notices = ROOT / "THIRD-PARTY-NOTICES.md"
    if notices.is_file(): shutil.copy2(notices, stage / "THIRD-PARTY-NOTICES.md")
    (stage / "LICENSES").mkdir()
    for origin, filename in [(ROOT / "third_party/quickjs/LICENSE", "QuickJS-MIT.txt"),
                             (Path(args.renderer) / "icu/LICENSE", "ICU-Unicode-3.txt")]:
        if not origin.is_file(): die("missing license text: " + str(origin))
        shutil.copy2(origin, stage / "LICENSES" / filename)
    (stage / "VERSION").write_text(ver + "\n", encoding="utf-8")
    (stage / "SDK-MANIFEST-NOTES.txt").write_text(
        "Blink/V8: NOT_INCLUDED في هذا الـ SDK. QuickJS هو محرك JS الفعلي.\n"
        "ICU data: ICU License (Unicode Inc.). QuickJS: MIT. انظر THIRD-PARTY-NOTICES.md.\n"
        "لا Node.js ولا Bun ولا متصفح خارجي مطلوب لتشغيل التطبيقات المبنية بهذا الـ SDK.\n"
        "رخصة Ultra نفسها: لم تُختر بعد (قرار مالك) — Ultra يبقى ALL RIGHTS RESERVED إلى حين قرار المالك.\n",
        encoding="utf-8")

    # 6) sdk.json — البصمات لكل ملف (يُكتب أخيرًا قبل الأرشفة)
    files = {}
    for f in sorted(stage.rglob("*")):
        if f.is_file() and f.name != "sdk.json":
            files[str(f.relative_to(stage))] = {"sha256": sha256_file(f), "size": f.stat().st_size}
    sdk_manifest = {
        "sdk_format": 1,
        "runtime_abi": {"c": "1.0", "cpp": "phase2-source-rebuild-required", "native_profile": "native-static-v0"},
        "sdk_version": ver,
        "platform": plat,
        "arch": arch,
        "config": args.config,
        "built_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(int(os.environ.get("SOURCE_DATE_EPOCH", time.time())))),
        "build_host": {"os": platform.platform(), "arch": arch,
                       "toolchain": subprocess.check_output(shlex.split(os.environ.get("CXX", "g++")) + ["--version"], text=True).splitlines()[0]},
        "module_roots": list(SDK_ROOT_MODULES), "module_closure": module_names,
        "shared_undefined_symbols_allowed": False,
        "components": {
            "ultra_core": {"version": ver, "included": True},
            "ucl": {"version": "1.0.0", "included": True},
            "gfx_ultra": {"version": ver, "included": True},
            "js_ultra(engine=quickjs)": {"version": QUICKJS_VERSION_STRING, "included": True},
            "webrt_ultra": {"version": ver, "included": True},
            "net_ultra": {"version": ver, "included": True},
            "upal_ultra": {"version": ver, "included": True},
            "gfxvulkan_ultra": {"version": ver, "included": True},
            "icu_ultra": {"version": ICU_VERSION_STRING, "included": True, "icu_dat": "share/ultra/icudtl.dat"},
            "blink": {"included": False, "reason": "not built on this pipeline yet (B1/B2)"},
            "v8": {"included": False, "reason": "not built on this pipeline yet (B2)"}
        },
        "profiles": {
            "compatibility": {"description": "كل المكونات المتوفرة — الأولوية للتوافق", "drop": []},
            "optimized": {"description": "اليوم = superset نفسه (لا حذف آمن مُثبت بعد — Adaptive Analyzer: droppable=[])", "drop": []}
        },
        "link": {"shared": f"-L<prefix>/lib -lultra_runtime {' '.join('-l' + l for l in link_union)} -ldl -lpthread -lm",
                 "system_dependencies": link_union},
        "requirements": {"ram_mb_app_build_recommended": 4096, "disk_mb_sdk_unpacked": 0,
                          "notes": "بناء التطبيقات لا يحتاج إعادة بناء المحرك ولا gn/ninja ولا Chromium"},
        "files": files,
    }
    manifest_path = stage / "sdk.json"
    manifest_path.write_text(json.dumps(sdk_manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    # 7) أرشفة + بصمة
    tarball = out_dir / f"{sdk_id}.tar.gz"
    with open(tarball, "wb") as stream, gzip.GzipFile(filename="", mode="wb", fileobj=stream, mtime=0) as compressed:
        with tarfile.open(fileobj=compressed, mode="w") as tar:
            for f in sorted(stage.rglob("*")):
                ti = tar.gettarinfo(str(f), arcname=str(Path(sdk_id) / f.relative_to(stage)))
                ti.mtime = 0; ti.uid = 0; ti.gid = 0; ti.uname = ""; ti.gname = ""
                if f.is_file():
                    with open(f, "rb") as fh: tar.addfile(ti, fh)
                else:
                    tar.addfile(ti)
    digest = sha256_file(tarball)
    (out_dir / f"{sdk_id}.tar.gz.sha256").write_text(f"{digest}  {sdk_id}.tar.gz\n", encoding="utf-8")

    total = sum(f["size"] for f in files.values())
    summary = {
        "sdk_id": sdk_id, "stage_dir": str(stage), "tarball": str(tarball),
        "tarball_bytes": tarball.stat().st_size, "tarball_sha256": digest,
        "files": len(files), "staged_bytes": total,
        "shared_lib_bytes": so.stat().st_size, "static_lib_bytes": a.stat().st_size,
        "icu_dat_bytes": icu_dst.stat().st_size,
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0

if __name__ == "__main__":
    sys.exit(main())
