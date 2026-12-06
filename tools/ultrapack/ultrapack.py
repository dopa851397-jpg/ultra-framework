#!/usr/bin/env python3
# Ultra Native Packaging System — الأدوات (A: Single Executable، B: Native Bundle،
# C: Adaptive Package + Dependency Analyzer، D: Library Mode).
#
# مبادئ غير قابلة للتفاوض (هرميًا):
#   1) لا حذف لمكوّن قد يُطلب ديناميكيًا دون إثبات آمن — عند الفشل: المجموعة الفائضة المحافِظة (superset).
#   2) لا Chromium/Electron/WebView داخل المخرجات — يُفحص strings + ldd ويُسجَّل في التقرير.
#   3) لا SUPPORTED لمنصّة دون بناء+تشغيل+اختبار حقيقي عليها — المنصات غير المتاحة تُعلن BLOCKED صراحةً.
#   4) UBuild يبقى نظام البناء — ultrapack أداة تغليف تستدعي UBuild ولا تستبدله.
#   5) كل رقم في التقرير مقاس على هذه الآلة، ولا يُعمَّم على عتاد لم يُختبر.
import argparse, hashlib, json, os, re, shutil, subprocess, sys, tarfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UBOOT = ROOT / "tools" / "uboot" / "uboot.py"
sys.path.insert(0, str(UBOOT.parent))
import uboot as ub  # noqa: E402  (إعادة استخدام اكتشاف الوحدات وترتيب الربط — لا نكرره)

PACK_MANIFEST = "packaging.json"

def die(msg, code=2):
    print(f"[ultrapack] ERROR: {msg}", file=sys.stderr); sys.exit(code)

def log(msg): print(f"[ultrapack] {msg}")

def load_packaging_manifest(module):
    p = Path(module.dir) / PACK_MANIFEST
    if not p.exists():
        die(f"module '{module.name}' has no {PACK_MANIFEST} — nothing declared to package")
    with open(p) as f:
        m = json.load(f)
    for key in ("resources", "app_id", "package_name", "version"):
        if key not in m: die(f"{p}: missing key '{key}'")
    return m

def resolve_resource_path(p):
    renderer = os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer")
    return p.replace("${ULTRA_RENDERER_ROOT}", renderer).replace("${ROOT}", str(ROOT))

# ---------------------------------------------------------------- dependency isolation
def dep_closure(modules, name):
    closure, seen = [], set()
    def add(n):
        for d in modules[n].deps:
            if d in seen: continue
            seen.add(d); add(d); closure.append(d)
    add(name)
    return closure

def link_order_libs(modules, name, out_dir):
    """نفس ترتيب uboot: closure معكوسة (الأكثر اعتمادًا أخيرًا)."""
    libs = []
    for d in reversed(dep_closure(modules, name)):
        libs.append(ub.artifact_path(modules[d], os.path.join(out_dir, d)))
    return libs

def module_objects(module, out_dir):
    mod_out = Path(out_dir) / module.name
    record = mod_out / ".build.json"
    if not record.is_file():
        die(f"missing UBuild object manifest in {mod_out} — rebuild {module.name}")
    state = json.loads(record.read_text(encoding="utf-8"))
    objs = state.get("objects", [])
    if not objs or any(not Path(p).is_file() or sha256_file(p) != state.get("inputs", {}).get(p) for p in objs):
        die(f"missing/corrupt objects in {mod_out} — rebuild {module.name}")
    return objs

def module_link_libs_union(modules, name):
    seen, libs = set(), []
    for d in reversed(dep_closure(modules, name)):
        for l in modules[d].link:
            if l not in seen: seen.add(l); libs.append(l)
    for l in modules[name].link:
        if l not in seen: seen.add(l); libs.append(l)
    return libs

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""): h.update(chunk)
    return h.hexdigest()

# ---------------------------------------------------------------- C: analyzer
# مجموعات الأنماط — كل نمط يُثبت "استخدامًا محتملًا" يدعمه تحليل ساكن فقط؛
# النتيجة تُعامل كدليل ظنّي لا برهان قاطع؛ لذا السياسة: المُرشَّحون للإسقاط = ∅ دائمًا
# ما لم يكن بوسع التحليل إثبات عدم-الاستخدام (مستحيل عمليًا مع JS ديناميكي).
FEATURE_PATTERNS = {
    "network_http":    [r"\bfetch\s*\(", r"ultra::net::", r"ExecuteRequest", r"\bXMLHttpRequest\b"],
    "network_websocket": [r"\bWebSocket\b", r"ConnectWebSocket"],
    "tls":             [r"SSL_", r"kCertVerify", r"verify_peer", r"X509_"],
    "dns":             [r"getaddrinfo", r"kDns"],
    "javascript":      [r"quickjs|JS_Eval|js_ultra|ultra::js"],
    "gpu_vulkan":      [r"vulkan|vk", r"Vk[A-Z]"],
    "icu_i18n":        [r"udata_|u_\w+|icudtl|icu_ultra"],
    "windowing":       [r"upal|wl_display|X11|xcb", r"Window\b"],
    "resources":       [r"ResourceManager|LoadResource", r"ultra::EmbeddedResource"],
    "storage":         [r"localStorage|sessionStorage|indexedDB|fopen|\bfstream\b"],
    "audio_video":     [r"AudioContext|<video|<audio|miniaudio|ALSA|PulseAudio"],
    "notifications":   [r"Notification", r"notify-send|libnotify"],
}
DYNAMIC_RISK_PATTERNS = {
    "js_eval":         [r"\beval\s*\(", r"new\s+Function\s*\("],
    "js_dynamic_import": [r"import\s*\("],
    "dlopen_dynamic":  [r"\bdlopen\s*\(|\bdlsym\s*\("],
    "resource_by_var": [r"LoadFile\s*\(\s*[a-z_]", r"EmbeddedResourceBytes\s*\(\s*[a-z_]"],
    "fetch_dynamic":   [r"fetch\s*\(\s*[a-z_]"],
}
COMPONENT_REASONS = {
    "ultra_core": "Ultra Core (ApplicationContext/ResourceManager/EventLoop/MemoryLedger)",
    "ucl": "Ultra Components Layer",
    "gfx_ultra": "Graphics Runtime (framebuffer/CPU path)",
    "gfxvulkan_ultra": "Vulkan GPU backend (dawn-vulkan)",
    "upal_ultra": "Native Platform Abstraction (X11 + Wayland)",
    "js_ultra": "JavaScript Engine Interface (QuickJS backend)",
    "quickjs": "QuickJS engine (vendored static)",
    "icu_ultra": "ICU data/runtime (Arabic shaping & numerals)",
    "net_ultra": "Networking Runtime (HTTP/HTTPS/WS + system OpenSSL TLS)",
    "webrt_ultra": "Web Runtime bridge (fetch/WebSocket → ultra::net)",
}

def scan_file(path):
    try:
        text = Path(path).read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return ""
    return text

def analyze_module(modules, name, out_dir):
    m = modules[name]
    srcs = []
    for pat in m.sources:
        p = pat.replace("${ULTRA_RENDERER_ROOT}", os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer"))
        p = p if os.path.isabs(p) else os.path.join(m.dir, p)
        import glob as _g
        srcs += _g.glob(p)
    used, dynamic_risks = {}, {}
    for f in sorted(set(srcs)):
        text = scan_file(f)
        for feat, pats in FEATURE_PATTERNS.items():
            for pat in pats:
                if re.search(pat, text):
                    used.setdefault(feat, []).append(os.path.relpath(f, ROOT))
                    break
        for risk, pats in DYNAMIC_RISK_PATTERNS.items():
            for pat in pats:
                if re.search(pat, text):
                    dynamic_risks.setdefault(risk, []).append(os.path.relpath(f, ROOT))
                    break
    closure = dep_closure(modules, name)
    linked = {d: COMPONENT_REASONS.get(d, "static-linked module") for d in closure}
    # القاعدة المحافِظة: لا إسقاط لأي مكوّن مرتبط static ما لم يثبت عدم استخدامه.
    # إثبات "عدم الاستخدام" غير ممكن ساكنيًا هنا (رؤوس JS ديناميكية/تقييد روابط)؛ لذا:
    #   adaptive_keep = كامل الـ closure + كل ما تشير إليه مخاطر الديناميكية
    #   droppable = []
    keep = list(dict.fromkeys(closure))
    analysis = {
        "module": name,
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "method": "static source scan + static link closure; conservative superset on any uncertainty — never drop without safe proof",
        "sources_scanned": sorted({os.path.relpath(f, ROOT) for f in srcs}),
        "used_features": {k: sorted(set(v)) for k, v in sorted(used.items())},
        "dynamic_risks": {k: sorted(set(v)) for k, v in sorted(dynamic_risks.items())},
        "linked_components": linked,
        "adaptive_keep": keep,
        "droppable_with_safe_proof": [],
        "analysis_limits": [
            "JS assets are not fully statically analyzable (eval/new Function/dynamic import/fetch(var) defeat static proof)",
            "on proof failure the packaging keeps the conservative superset — nothing is dropped",
            "size reduction comes from section GC (-ffunction-sections/-fdata-sections + --gc-sections when enabled) and stripping, not from removing modules",
        ],
    }
    out = Path(out_dir) / f"{name}-analysis.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(analysis, indent=2, ensure_ascii=False) + "\n")
    log(f"analysis -> {out}")
    return analysis, out

# ---------------------------------------------------------------- A: Single Executable
def cpp_escape(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')

def build_blob(resources, blob_path):
    entries, offset = [], 0
    with open(blob_path, "wb") as out:
        for name, path in resources:
            data = Path(path).read_bytes()
            out.write(data)
            entries.append((name, offset, len(data)))
            offset += len(data)
    return entries, offset

def write_wrapper(entries, blob_symbol_prefix, wrapper_path):
    lines = ['// مولَّد آليًا بواسطة ultrapack — Single Executable wrapper (لا تعدّله).',
             '#include "ultra/embedded_resources.hpp"',
             '#include <cstddef>', '',
             f'extern "C" const unsigned char {blob_symbol_prefix}_start[];',
             f'extern "C" const unsigned char {blob_symbol_prefix}_end[];', '',
             'namespace ultra {', '',
             'static const EmbeddedResourceEntry kEntries[] = {']
    for name, off, size in entries:
        lines.append(f'  {{"{cpp_escape(name)}", {off}ull, {size}ull}},')
    lines += ['};', '',
             'namespace {',
             'struct Registrar {',
             '  Registrar() {',
             f'    ultra::RegisterEmbeddedResources(kEntries, sizeof(kEntries) / sizeof(kEntries[0]),',
             f'        reinterpret_cast<const uint8_t*>({blob_symbol_prefix}_start),',
             f'        static_cast<size_t>({blob_symbol_prefix}_end - {blob_symbol_prefix}_start));',
             '  }',
             '} kRegistrar;',
             '}  // namespace',
             '', '}  // namespace ultra', '']
    Path(wrapper_path).write_text("\n".join(lines))

def emit_single_exe(modules, name, out_path, strip, config="release"):
    m = modules[name]
    out_dir = str(ROOT / "build")
    # 1) ابنِ بالوضع الاعتيادي أولاً (تضمن freshness لكل deps + objects)
    rc = subprocess.call([sys.executable, str(UBOOT), "--jobs", "2", "build", name], cwd=ROOT)
    if rc != 0: die("uboot build failed — cannot package")
    analysis, analysis_path = analyze_module(modules, name, os.path.join(out_dir, "pkg"))
    pkg = load_packaging_manifest(m)
    # 2) الموارد = المعلنة + تحليل الـ Adaptive Package نفسه مضمّنًا (شفافية الحزمة)
    resources = [(r["name"], resolve_resource_path(r["path"])) for r in pkg["resources"]]
    for _n, p in resources:
        if not Path(p).exists(): die(f"resource not found: {p}")
    resources.append(("packaging/analysis.json", str(analysis_path)))
    staging = Path(out_dir) / "pkg" / name / "staging"
    staging.mkdir(parents=True, exist_ok=True)
    blob_bin = staging / "ultra_packaging_blob.bin"
    entries, blob_size = build_blob(resources, blob_bin)
    prefix = "_binary_ultra_packaging_blob_bin"
    blob_o = staging / "ultra_packaging_blob.o"
    r = subprocess.run(["objcopy", "-I", "binary", "-O", "elf64-x86-64",
                        "--rename-section", ".data=.ultra_blob,alloc,load,readonly,data,contents",
                        str(blob_bin.name), str(blob_o)],
                       cwd=staging, capture_output=True, text=True)
    if r.returncode != 0: die(f"objcopy failed: {r.stderr}")
    wrapper_cpp = staging / "ultra_embedded_resources_blob.cpp"
    write_wrapper(entries, prefix, wrapper_cpp)
    wrapper_o = staging / "ultra_embedded_resources_blob.o"
    r = subprocess.run(["g++", "-std=c++20", "-O2", f"-I{ROOT/'core'/'include'}",
                        "-c", str(wrapper_cpp), "-o", str(wrapper_o)],
                       capture_output=True, text=True)
    if r.returncode != 0: die(f"wrapper compile failed: {r.stderr}")
    # 3) الربط: objects التطبيق + wrapper + blob ثم deps بترتيب uboot المعكوس
    objs = module_objects(m, out_dir)
    dep_libs = link_order_libs(modules, name, out_dir)
    libs = module_link_libs_union(modules, name)
    out_path = Path(out_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    cmd = ["g++"] + objs + [str(wrapper_o), str(blob_o)] + dep_libs + [f"-l{l}" for l in libs] + ["-o", str(out_path)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: die(f"single-exe link failed:\n{r.stderr}")
    result = {
        "kind": "single-exe",
        "module": name,
        "output": str(out_path),
        "resources": [{"name": n, "size": s, "sha256": sha256_file(p)} for (n, _o, s), (nn, p) in zip(entries, resources)],
        "blob_bytes": blob_size,
        "elf_size": out_path.stat().st_size,
        "elf_sha256": sha256_file(out_path),
        "linked_libs_system": libs,
        "analysis_embedded": "packaging/analysis.json",
    }
    if strip:
        stripped = out_path.with_suffix(out_path.suffix + ".stripped")
        shutil.copy2(out_path, stripped)
        subprocess.run(["strip", str(stripped)], check=True)
        result["stripped_output"] = str(stripped)
        result["stripped_size"] = stripped.stat().st_size
    return result

# ---------------------------------------------------------------- B: Native Bundle (Linux هنا؛ البقية BLOCKED بأمانة)
def make_portable_tarball(binary, pkg, out_dir):
    name = f"{pkg['package_name']}-{pkg['version']}-linux-{os.uname().machine}"
    stage = Path(out_dir) / name
    if stage.exists(): shutil.rmtree(stage)
    (stage / "bin").mkdir(parents=True)
    shutil.copy2(binary, stage / "bin" / pkg["package_name"])
    os.chmod(stage / "bin" / pkg["package_name"], 0o755)
    (stage / "README.md").write_text(
        f"# {pkg['product_name']} {pkg['version']}\n\n"
        f"Ultra Native Application — حزمة portables (Linux x86-64).\n\n"
        f"التشغيل: `./bin/{pkg['package_name']}` — لا حاجة لأي تبعية خارجية غير مكتبات النظام القياسية (ldd مرفق في تقرير التوثيق).\n\n"
        f"البناء: Ultra Native Application Architecture (لا Electron/لا Chromium/لا WebView).\n")
    notices = ROOT / "THIRD-PARTY-NOTICES.md"
    if notices.exists():
        shutil.copy2(notices, stage / "THIRD-PARTY-NOTICES.md")
    tar_path = Path(out_dir) / (name + ".tar.gz")
    with tarfile.open(tar_path, "w:gz") as tf:
        tf.add(stage, arcname=name)
    return tar_path

# خريطة soname→حزمة Debian/Ubuntu — يدوية ومُوثّقة؛ dpkg -S غير موثوق هنا (rootfs غير Debian-managed).
SONAME_TO_DEB = {
    "libc": "libc6", "libm": "libc6", "libdl": "libc6", "libpthread": "libc6", "librt": "libc6",
    "ld-linux-x86-64": "libc6", "libresolv": "libc6",
    "libgcc_s": "libgcc-s1", "libstdc++": "libstdc++6",
    "libssl": "libssl3 | libssl1.1", "libcrypto": "libssl3 | libssl1.1",
    "libx11": "libx11-6", "libxcb": "libxcb1", "libxkbcommon": "libxkbcommon0",
    "libwayland-client": "libwayland-client0", "libwayland-egl": "libwayland-egl1",
    "libvulkan": "libvulkan1", "libz": "zlib1g", "liblzma": "liblzma5",
}

def deb_depends(binary):
    """احسب Depends من ldd الحقيقي (لا تخمين): كل مكتبة مرتبطة تظهر في Depends أو تُسجَّل كغير مُعيَّنة."""
    deps, unmapped = set(), []
    ldd = subprocess.run(["ldd", str(binary)], capture_output=True, text=True).stdout
    for mline in ldd.splitlines():
        mm = re.match(r"\s*([\w.+\-]+)\.so", mline)
        if not mm: continue
        lib = mm.group(1)
        if lib in ("linux-vdso",): continue
        pkg = SONAME_TO_DEB.get(lib)
        if pkg: deps.add(pkg)
        else: unmapped.append(lib)
    if unmapped:
        print(f"[ultrapack] WARNING: no Debian mapping for: {', '.join(unmapped)} — omitted from Depends (review before distribution)", file=sys.stderr)
    return sorted(deps) or ["libc6"]

def make_deb(binary, pkg, out_dir):
    name = pkg["package_name"]
    arch = {"x86_64": "amd64", "aarch64": "arm64", "armv7l": "armhf"}.get(os.uname().machine, os.uname().machine)
    ctrl_root = Path(out_dir) / f"{name}-deb-root"
    if ctrl_root.exists(): shutil.rmtree(ctrl_root)
    (ctrl_root / "DEBIAN").mkdir(parents=True)
    (ctrl_root / f"usr/bin").mkdir(parents=True)
    (ctrl_root / f"usr/share/applications").mkdir(parents=True)
    (ctrl_root / f"usr/share/doc/{name}").mkdir(parents=True)
    shutil.copy2(binary, ctrl_root / f"usr/bin/{name}")
    os.chmod(ctrl_root / f"usr/bin/{name}", 0o755)
    desktop = pkg.get("desktop", {})
    (ctrl_root / "usr/share/applications" / f"{pkg['app_id']}.desktop").write_text(
        "[Desktop Entry]\nType=Application\n"
        f"Name={desktop.get('Name', pkg['product_name'])}\n"
        f"Comment={desktop.get('Comment', pkg['description'])}\n"
        f"Exec=/usr/bin/{name}\nIcon={name}\nCategories={desktop.get('Categories', 'Utility;')}\n"
        "Terminal=false\n")
    (ctrl_root / f"usr/share/doc/{name}/README.md").write_text(
        f"# {pkg['product_name']}\n\nUltra Native Application (لا Electron/لا Chromium/لا WebView).\n")
    installed_size = sum(p.stat().st_size for p in ctrl_root.rglob("*") if p.is_file()) // 1024
    (ctrl_root / "DEBIAN/control").write_text(
        f"Package: {name}\nVersion: {pkg['version']}\nSection: utils\nPriority: optional\n"
        f"Architecture: {arch}\nMaintainer: Ultra Framework <dev@ultra.local>\n"
        f"Installed-Size: {installed_size}\n"
        f"Depends: {', '.join(deb_depends(binary))}\n"
        f"Description: {pkg['description']}\n")
    deb_path = Path(out_dir) / f"{name}_{pkg['version']}_{arch}.deb"
    r = subprocess.run(["dpkg-deb", "--root-owner-group", "--build", str(ctrl_root), str(deb_path)],
                       capture_output=True, text=True)
    if r.returncode != 0: die(f"dpkg-deb failed: {r.stderr}")
    info = subprocess.run(["dpkg-deb", "--info", str(deb_path)], capture_output=True, text=True).stdout
    (Path(out_dir) / f"{name}-deb-info.txt").write_text(info)
    return deb_path

def cmd_bundle(args):
    modules = ub.discover_modules(str(ROOT))
    if args.module not in modules: die(f"unknown module '{args.module}'")
    m = modules[args.module]
    if m.kind != "executable": die(f"module '{args.module}' is kind={m.kind} — bundle requires executable")
    pkg = load_packaging_manifest(m)
    out_dir = Path(args.out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    if args.target != "linux":
        log(f"BLOCKED: target '{args.target}' — لا يوجد عتاد/أداة بناء/تشغيل حقيقي على هذا المضيف (Linux x86-64 فقط).")
        log("لا SUPPORTED دون بناء+تشغيل+اختبار على المنصة نفسها — يُبلَّغ كـ BLOCKED في التقرير.")
        return 3
    exe_result = emit_single_exe(modules, args.module, out_dir / f"{pkg['package_name']}-single-exe", strip=True)
    artifacts = {"single_exe_stripped": exe_result["stripped_output"],
                 "single_exe_stripped_size": exe_result["stripped_size"]}
    if args.format in ("portable", "all"):
        t = make_portable_tarball(exe_result["stripped_output"], pkg, out_dir)
        artifacts["portable_tarball"] = str(t)
        artifacts["portable_tarball_size"] = t.stat().st_size
        log(f"portable -> {t} ({t.stat().st_size} bytes)")
    if args.format in ("deb", "all"):
        d = make_deb(exe_result["stripped_output"], pkg, out_dir)
        artifacts["deb"] = str(d)
        artifacts["deb_size"] = d.stat().st_size
        log(f"deb -> {d} ({d.stat().st_size} bytes)")
    meta = {"module": args.module, "target": "linux", "formats_built": args.format,
            "artifacts": artifacts,
            "not_built": {"windows": "BLOCKED — لا Windows host/toolchain/test machine",
                          "macos": "BLOCKED — لا macOS host/toolchain/test machine",
                          "android": "BLOCKED — لا Android SDK/device test machine",
                          "ios": "BLOCKED — لا macOS/Xcode/signing/test device"},
            "note": "Windows/macOS/Android/iOS تُعلَن BLOCKED صراحةً — لا SUPPORTED دون بناء+تشغيل+اختبار فعلي"}
    (out_dir / f"{pkg['package_name']}-bundle-manifest.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(meta, indent=2, ensure_ascii=False))
    return 0

# ---------------------------------------------------------------- D: Library Mode
def cmd_library(args):
    modules = ub.discover_modules(str(ROOT))
    out_dir = Path(args.out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    # 1) كل الوحدات البرمجية (لا tests/apps) تُربط كـ shared library واحدة
    lib_names = [n for n in ub.topo_order(modules)
                 if modules[n].kind == "static_lib"]
    # الكائنات العادية مبنية بـ -fvisibility=hidden → لن تُصدَّر أي رموز Ultra من .so.
    # الحل الأمين: إعادة ترجمة كل المصادر بنفس الأعلام لكن برؤية default (لا رموز مختلقة).
    from concurrent.futures import ThreadPoolExecutor
    renderer = os.environ.get("ULTRA_RENDERER_ROOT", "/home/user/my-web-renderer")
    obj_dir = out_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    jobs = []
    link_union, seen = [], set()
    for n in lib_names:
        m = modules[n]
        for l in m.link:
            if l not in seen: seen.add(l); link_union.append(l)
        cflags = [f for f in m.cxxflags if f != "-fvisibility=hidden"] + ["-fvisibility=default"]
        cf = [f for f in m.cflags if f != "-fvisibility=hidden"] + ["-fvisibility=default"]
        inc = [f"-I{ub.expand(d, str(ROOT), renderer, m.dir)}" for d in m.include_dirs]
        defs = [f"-D{d}" for d in m.defines]
        for src in m.resolve_sources(renderer):
            obj = obj_dir / (n + "_" + Path(src).stem + "_" + hashlib.sha1(src.encode()).hexdigest()[:8] + ".o")
            if src.endswith(".c"):
                cmd = ["gcc", ub.std_flag("c11"), *ub.COMMON_WARNINGS, *cf, "-O2", "-fPIC", *defs, *inc, "-c", src, "-o", str(obj)]
            else:
                cmd = ["g++", ub.std_flag(m.std), *ub.COMMON_WARNINGS, *cflags, "-O2", "-fPIC", *defs, *inc, "-c", src, "-o", str(obj)]
            jobs.append((n, src, obj, cmd))
    log(f"recompiling {len(jobs)} object(s) with -fvisibility=default for shared lib ...")
    def run_job(job):
        n, src, obj, cmd = job
        r = subprocess.run(cmd, capture_output=True, text=True)
        return (n, src, obj, r.returncode, r.stderr)
    failures = 0
    objects = []
    with ThreadPoolExecutor(max_workers=2) as pool:
        for n, src, obj, rc, stderr in pool.map(run_job, jobs):
            if rc != 0:
                failures += 1
                if failures <= 3: print(f"[ultrapack] compile failed: {src}\n{stderr}", file=sys.stderr)
            else:
                objects.append(str(obj))
    if failures: die(f"{failures} object(s) failed to compile for library mode")
    so = out_dir / "libultra_runtime.so"
    cmd = ["g++", "-shared", "-Wl,-soname,libultra_runtime.so", "-o", str(so)] + objects + \
          [f"-l{l}" for l in link_union] + ["-ldl", "-lpthread", "-lm"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: die(f"shared link failed:\n{r.stderr}")
    # 2) انسخ الرؤوس العامة (core + مفتاح embedded_resources)
    inc_out = out_dir / "include" / "ultra"
    if inc_out.exists(): shutil.rmtree(inc_out)
    shutil.copytree(ROOT / "core" / "include" / "ultra", inc_out)
    # 3) pkg-config
    (out_dir / "libultra_runtime.pc").write_text(
        f"prefix={out_dir}\nlibdir=${{prefix}}\nincludedir=${{prefix}}/include\n\n"
        f"Name: libultra_runtime\nDescription: Ultra Native Application Runtime (shared)\n"
        f"Version: 0.1.0\nLibs: -L${{libdir}} -lultra_runtime {'-l' + ' -l'.join(link_union)}\n"
        f"Cflags: -I${{includedir}}\n")
    # 4) مثال دمج حقيقي يُبنى ويُشغّل: برنامج خارجي بلا UBuild
    demo_src = out_dir / "embed_demo.cpp"
    demo_src.write_text(
        '// مثال دمج: استعمال Ultra Runtime كمكتبة native من برنامج خارجي (بلا UBuild).\n'
        '#include "ultra/resource_manager.hpp"\n'
        '#include "ultra/embedded_resources.hpp"\n'
        '#include <cstdio>\n'
        '#define ULTRA_EMBED_DEMO_VERSION "0.1.0"\n'
        'int main() {\n'
        '  std::printf("ultra library mode — version %s\\n", ULTRA_EMBED_DEMO_VERSION);\n'
        '  ultra::ResourceManager rm;\n'
        '  const char* p = "/home/user/my-web-renderer/icu/common/icudtl.dat";\n'
        '  auto r = rm.LoadFile(p, ultra::ResourceKind::kBinary);\n'
        '  if (!r.ok) { std::fprintf(stderr, "load failed: %%s\\n", r.error.c_str()); return 1; }\n'
        '  const ultra::Resource* res = rm.Get(r.id);\n'
        '  std::printf("ResourceManager load ok — %zu bytes\\n", res ? res->bytes.size() : 0);\n'
        '  std::printf("embedded resources visible from this .so: %zu\\n", ultra::EmbeddedResourceCount());\n'
        '  return 0;\n'
        '}\n')
    demo_bin = out_dir / "embed_demo"
    r = subprocess.run(["g++", "-std=c++20", f"-I{out_dir/'include'}", str(demo_src),
                        f"-L{out_dir}", "-lultra_runtime", f"-Wl,-rpath,{out_dir}",
                        "-o", str(demo_bin)], capture_output=True, text=True)
    if r.returncode != 0: die(f"embed demo build failed:\n{r.stderr}")
    demo = subprocess.run([str(demo_bin)], capture_output=True, text=True, env={"PATH": "/usr/bin:/bin"})
    (out_dir / "embed_demo.log").write_text(demo.stdout + demo.stderr)
    result = {"kind": "library-mode",
              "shared_library": str(so), "size": so.stat().st_size,
              "soname": "libultra_runtime.so",
              "headers": str(inc_out),
              "pkg_config": str(out_dir / "libultra_runtime.pc"),
              "embed_demo": str(demo_bin),
              "embed_demo_exit": demo.returncode,
              "embed_demo_output": (demo.stdout + demo.stderr).strip(),
              "linked_system_libs": link_union}
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0 if demo.returncode == 0 else 1

# ---------------------------------------------------------------- verify / measurements
def cmd_verify(args):
    out_dir = Path(args.out_dir); out_dir.mkdir(parents=True, exist_ok=True)
    binary = Path(args.binary).resolve()
    if not binary.exists(): die(f"binary not found: {binary}")
    findings = {"binary": str(binary), "size_bytes": binary.stat().st_size,
                "sha256": sha256_file(binary)}
    # ldd — المكتبات الخارجية (النظام مسموح؛ Chromium/Electron مرفوضتان)
    ldd = subprocess.run(["ldd", str(binary)], capture_output=True, text=True).stdout
    findings["ldd"] = ldd.strip().splitlines()
    findings["ldd_missing"] = [l for l in ldd.splitlines() if "not found" in l]
    # strings scan — فحص رشيق (دلالي لا قاطع)
    strs_lines = subprocess.run(["strings", str(binary)], capture_output=True, text=True).stdout.splitlines()
    # مطابقة كلمات كاملة فقط — "electronvolt" (وحدة قياس في ICU) ليست Electron
    banned_re = {b: re.compile(r"\b" + re.escape(b) + r"\b", re.I)
                 for b in ["electron", "chromium", "miniblink", "nwjs", "qtwebengine", "libcef", "webview2", "webkit2gtk", "CefBrowser", "RenderWidgetHost"]}
    findings["banned_strings_found"] = []
    for b, rx in banned_re.items():
        hits = [l for l in strs_lines if rx.search(l)][:5]
        if hits:
            findings["banned_strings_found"].append({"term": b, "sample_lines": hits})
    findings["banned_scan_note"] = "word-boundary regex over `strings` output; heuristic signal, not proof — review samples"

    # تشغيل نظيف: بيئة فارغة + cwd/home مؤقتان + مسار renderer غير موجود
    run_home = out_dir / "clean-home"; run_cwd = out_dir / "clean-cwd"
    for d in (run_home, run_cwd):
        if d.exists(): shutil.rmtree(d)
        d.mkdir(parents=True)
    env = {"PATH": "/usr/bin:/bin", "HOME": str(run_home)}
    t0 = time.time()
    run = subprocess.run([str(binary), "--out-dir", str(run_cwd), "--renderer", "/nonexistent-ultra-renderer"],
                         capture_output=True, text=True, env=env, cwd=run_cwd, timeout=120)
    dt = time.time() - t0
    findings["clean_run"] = {
        "env": env, "cwd": str(run_cwd), "renderer_root_arg": "/nonexistent-ultra-renderer (embedded resources must carry the app)",
        "exit_code": run.returncode, "wall_time_s": round(dt, 3),
        "stdout_tail": run.stdout.strip().splitlines()[-6:],
        "stderr_tail": run.stderr.strip().splitlines()[-10:],
        "embedded_blob_marker": "embedded blob" in run.stderr,
        "result_pass": "RESULT: PASS" in run.stderr or "RESULT: PASS" in run.stdout,
    }
    report = out_dir / "verify-report.json"
    report.write_text(json.dumps(findings, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(findings, indent=2, ensure_ascii=False))
    return 0 if (not findings["ldd_missing"] and not findings["banned_strings_found"]
                 and findings["clean_run"]["exit_code"] == 0) else 1

# ---------------------------------------------------------------- single-exe cmd + main
def cmd_single_exe(args):
    modules = ub.discover_modules(str(ROOT))
    if args.module not in modules: die(f"unknown module '{args.module}'")
    m = modules[args.module]
    if m.kind != "executable": die(f"module '{args.module}' is kind={m.kind} — single-exe requires executable")
    out = Path(args.out_dir); out.mkdir(parents=True, exist_ok=True)
    pkg = load_packaging_manifest(m)
    exe = out / f"{pkg['package_name']}-single-exe"
    result = emit_single_exe(modules, args.module, exe, strip=args.strip)
    (out / f"{pkg['package_name']}-single-exe.json").write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps(result, indent=2, ensure_ascii=False))
    return 0

def cmd_analyze(args):
    modules = ub.discover_modules(str(ROOT))
    if args.module not in modules: die(f"unknown module '{args.module}'")
    analysis, out = analyze_module(modules, args.module, str(ROOT / "build" / "pkg"))
    print(json.dumps(analysis, indent=2, ensure_ascii=False))
    return 0

def main():
    ap = argparse.ArgumentParser(prog="ultrapack",
        description="Ultra Native Packaging System — A:Single Executable B:Native Bundle C:Adaptive/Analyzer D:Library Mode")
    sub = ap.add_subparsers(dest="command", required=True)

    a = sub.add_parser("analyze", help="C: Dependency Analyzer — static scan + conservative superset")
    a.add_argument("module"); a.set_defaults(func=cmd_analyze)

    s = sub.add_parser("single-exe", help="A: Single Executable — embed resources+analysis, one file")
    s.add_argument("module"); s.add_argument("--out-dir", default=str(ROOT / "build" / "pkg"))
    s.add_argument("--strip", action="store_true"); s.set_defaults(func=cmd_single_exe)

    b = sub.add_parser("bundle", help="B: Native Bundle — linux portable tar.gz / .deb (others BLOCKED)")
    b.add_argument("module"); b.add_argument("--target", default="linux",
                                              choices=["linux", "windows", "macos", "android", "ios"])
    b.add_argument("--format", default="all", choices=["portable", "deb", "all"])
    b.add_argument("--out-dir", default=str(ROOT / "build" / "pkg")); b.set_defaults(func=cmd_bundle)

    l = sub.add_parser("library", help="D: Library Mode — libultra_runtime.so + headers + embed demo")
    l.add_argument("--out-dir", default=str(ROOT / "build" / "pkg" / "libultra_runtime"))
    l.set_defaults(func=cmd_library)

    v = sub.add_parser("verify", help="clean-env verify: env -i run, ldd, strings scan, sha256/size")
    v.add_argument("binary"); v.add_argument("--out-dir", default=str(ROOT / "build" / "pkg" / "verify"))
    v.set_defaults(func=cmd_verify)

    args = ap.parse_args()
    return args.func(args)

if __name__ == "__main__":
    sys.exit(main())
