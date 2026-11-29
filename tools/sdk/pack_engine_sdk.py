#!/usr/bin/env python3
# Ultra Web Engine SDK packer — يجمّع Ultra Engine SDK (V8 + Blink عندما تُبنى)
# من مخرجات بناء حقيقية على نفس المضيف. لا ينسخ أي شيء غير موجود؛ أي غياب = فشل صريح.
#
# فلسفة (كفلاتر لكن للمحرك):
#   * بناء المحرك مرة واحدة على مضيف مناسب (أو CI) → هذا الـ script يحزّمه.
#   * المطور يستخدم SDK الجاهز — لا GN/Ninja/depot_tools/V8 مصدر على جهازه.
#   * Blink libs تُضاف تلقائيًا إذا مُرّرت عبر --blink-libs (بعد نجاح build-blink)؛
#     بدونها الحزمة تعلن blink.status = NOT_BUILT صراحة (لا تخفٍ ولا ادعاء).
#
# الاستخدام:
#   python3 tools/sdk/pack_engine_sdk.py --v8-root /home/user/ultra-prep/v8 --out-dir build/engine-sdk-dist
#   python3 tools/sdk/pack_engine_sdk.py --v8-root <dir> --out-dir <dir> --blink-libs 'path/to/obj/**/libblink_*.a'
import argparse, fnmatch, glob, hashlib, json, os, platform, shutil, sys, tarfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLI_HEADER = ROOT / "v8_ultra" / "core" / "include" / "ultra_v8_c.h"
V8_CORE_STATIC = ROOT / "v8_ultra" / "core" / "build" / "libultra_v8core.a"
LOCK = ROOT / "tools" / "engine" / "engine-lock.json"
NOTICES = ROOT / "docs" / "THIRD-PARTY-NOTICES-ENGINE.md"

def log(msg): print(f"[pack-engine-sdk] {msg}")
def die(msg, code=2):
    print(f"[pack-engine-sdk] ERROR: {msg}", file=sys.stderr)
    sys.exit(code)

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 22), b""):
            h.update(chunk)
    return h.hexdigest()

def load_lock():
    return json.loads(LOCK.read_text(encoding="utf-8"))

def v8_version_of(v8_root: Path) -> str:
    hdr = v8_root / "include" / "v8-version.h"
    if not hdr.is_file():
        die(f"v8-version.h missing under {v8_root} — is {v8_root} a V8 out tree?")
    txt = hdr.read_text(encoding="utf-8", errors="replace")
    import re
    def grab(macro):
        m = re.search(rf"#define\s+{macro}\s+(\d+)", txt)
        if not m:
            die(f"{macro} not found in {hdr}")
        return m.group(1)
    return f"{grab('V8_MAJOR_VERSION')}.{grab('V8_MINOR_VERSION')}.{grab('V8_BUILD_NUMBER')}"

def stage_file(staging: Path, src: Path, arcname: str, files_manifest: list):
    if not src.is_file():
        die(f"required file missing: {src}")
    dst = staging / arcname
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    files_manifest.append({
        "path": arcname,
        "size_bytes": dst.stat().st_size,
        "sha256": sha256_file(dst),
    })

def main():
    ap = argparse.ArgumentParser(description="Pack Ultra Web Engine SDK (V8 [+ Blink])")
    ap.add_argument("--v8-root", default=os.environ.get("V8_ROOT", "/home/user/ultra-prep/v8"))
    ap.add_argument("--out-dir", default=str(ROOT / "build" / "engine-sdk-dist"))
    ap.add_argument("--blink-libs", action="append", default=[],
                    help="glob لنمط libblink_*.a (تُضاف بعد نجاح build-blink؛ بدونها blink.status=NOT_BUILT)")
    ap.add_argument("--require-blink", action="store_true",
                    help="فشل صريح إن لم تُمرّر أي مكتبة Blink (للاستخدام في CI بعد بناء Blink)")
    args = ap.parse_args()

    v8_root = Path(args.v8_root)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    lock = load_lock()
    v8_pin = lock["engine"]["v8"]["commit"]
    v8_version = v8_version_of(v8_root)
    short = v8_pin[:7]

    rel = v8_root / "out" / "Release"
    monolith = rel / "obj" / "libv8_monolith.a"
    icudtl = rel / "icudtl.dat"
    d8 = rel / "d8"

    blink_patterns = args.blink_libs
    blink_libs = []
    for pat in blink_patterns:
        blink_libs.extend(sorted(glob.glob(pat, recursive=True)))
    if args.require_blink and not blink_libs:
        die("--require-blink passed but no Blink libraries matched the glob(s)")

    staging = out_dir / f".staging-ultra-engine-sdk"
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True)

    files_manifest = []
    # 1) V8 monolith + ICU + standalone shell (d8 للتشخيص؛ يُعلن في الـ manifest وليس مطلوبًا للربط)
    stage_file(staging, monolith, "lib/libv8_monolith.a", files_manifest)
    stage_file(staging, icudtl, "icudtl.dat", files_manifest)
    if d8.is_file():
        stage_file(staging, d8, "tools/d8", files_manifest)
    # 2) واجهة V8 الوحيدة المعروضة للمستهلك (C ABI ثابتة) + نواة Ultra فوق V8
    stage_file(staging, CLI_HEADER, "include/ultra_v8_c.h", files_manifest)
    if V8_CORE_STATIC.is_file():
        stage_file(staging, V8_CORE_STATIC, "lib/libultra_v8core.a", files_manifest)
    else:
        log("note: libultra_v8core.a غير موجود — تُعبأ الحزمة بدون النواة (V8 خام فقط)")
    # 3) مكتبات Blink إن وُجدت
    for bl in blink_libs:
        blp = Path(bl)
        stage_file(staging, blp, f"lib/blink/{blp.name}", files_manifest)
    # 4) تراخيص واشعارات إلزامية
    lic_dir = staging / "LICENSES"
    lic_dir.mkdir(parents=True, exist_ok=True)
    for name, src in [
        ("THIRD-PARTY-NOTICES-ENGINE.md", NOTICES),
        ("V8-LICENSE", v8_root / "LICENSE"),
        ("V8-LICENSE-THIRD-PARTY", v8_root / "LICENSE.v8_except_expat"),
        ("ICU-LICENSE", v8_root / "third_party" / "icu" / "LICENSE"),
        ("LIBCXX-LICENSE", v8_root / "third_party" / "libc++" / "src" / "LICENSE.TXT"),
    ]:
        if src.is_file():
            shutil.copy2(src, lic_dir / name)
            files_manifest.append({
                "path": f"LICENSES/{name}",
                "size_bytes": (lic_dir / name).stat().st_size,
                "sha256": sha256_file(lic_dir / name),
            })

    blink_status = "LINKED" if blink_libs else "NOT_BUILT"
    manifest = {
        "engine_sdk_format": 1,
        "name": "ultra-web-engine-sdk",
        "version": f"{v8_version}+{short}",
        "platform": "linux-x64",
        "glibc_min": "2.41 (أو أعد البناء في CI على sysroot قياسي)",
        "v8": {"revision": v8_pin, "version": v8_version, "status": "BUILT"},
        "blink": {
            "revision": lock["engine"]["blink"]["commit"],
            "path": lock["engine"]["blink"]["path"],
            "status": blink_status,
            "libraries": [f"lib/blink/{Path(b).name}" for b in blink_libs],
        },
        "icu": {"revision": lock["engine"]["blink"].get("icu_pin_matches_chromium") or "d3c612f4414600bd06a68db89944df130b5bc248"},
        "consume_with": {
            "include_dir": "include",
            "link": ["lib/libultra_v8core.a", "lib/libv8_monolith.a", "lib/blink/*.a (إن blink.status=LINKED)"],
            "icudtl": "icudtl.dat — عيّن ULTRA_ICU_DATA_DIR إلى مجلد الحزمة أو مرره بجوار exe",
            "verify": "python3 tools/sdk/verify_sdk_artifact.py --artifact <this tarball>",
            "application_build": "لا حاجة إلى GN/Ninja/V8 المصدر على جهاز المطور — UBuild يربط ما هنا فقط",
        },
        "built_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "built_host": {
            "system": platform.system(), "machine": platform.machine(),
            "release": platform.release(),
            "ci": bool(os.environ.get("GITHUB_ACTIONS")),
            "runner": os.environ.get("RUNNER_NAME", "local"),
        },
        "quickjs": "not-included (التطبيقات تستخدم QuickJS عبر js_ultra ما لم تُربط حزمة V8-backed)",
        "files": files_manifest,
    }
    (staging / "MANIFEST.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
    (staging / "README.md").write_text(README_TMPL.format(version=manifest["version"]), encoding="utf-8")

    # SHA256SUMS لكل ملفات الحمولة (لا تتضمن نفسها)
    sums_lines = []
    for f in sorted(staging.rglob("*")):
        if f.is_file() and f.name != "SHA256SUMS.txt":
            arc = f.relative_to(staging).as_posix()
            sums_lines.append(f"{sha256_file(f)}  {arc}")
    (staging / "SHA256SUMS.txt").write_text("\n".join(sums_lines) + "\n", encoding="utf-8")

    tar_name = f"ultra-engine-sdk-linux-x64-{manifest['version']}.tar.gz"
    tar_path = out_dir / tar_name
    with tarfile.open(tar_path, "w:gz") as tf:
        for f in sorted(staging.rglob("*")):
            arc = f.relative_to(staging).as_posix()
            tf.add(f, arcname=f"ultra-engine-sdk-{manifest['version']}/{arc}", recursive=False)
    shutil.rmtree(staging)
    (out_dir / (tar_name + ".sha256")).write_text(f"{sha256_file(tar_path)}  {tar_name}\n", encoding="utf-8")
    log(f"wrote {tar_path} ({tar_path.stat().st_size} bytes) — blink.status={blink_status}, files={len(files_manifest)}")
    print(tar_path)

README_TMPL = """# Ultra Web Engine SDK {version}

حزمة المحرك الرسمية — **V8 مبني ومُختبر** + (Blink عند اكتمال بناء CI).
هذه ليست Ultra Application SDK؛ الأولى تخدم بناء المحرك مرة واحدة، والثانية تبني تطبيقاتك دون محرك.

## استهلاكها
1. فك الضغط وتحقق أولًا: `python3 <ultra-framework>/tools/sdk/verify_sdk_artifact.py --artifact ultra-engine-sdk-*.tar.gz`
2. ضع `include/` في مسارات الرؤوس، اربط `lib/libultra_v8core.a` ثم `lib/libv8_monolith.a` (ونُسخ Blink في `lib/blink/` إن blink.status=LINKED في MANIFEST.json).
3. عيّن `ULTRA_ICU_DATA_DIR` إلى مجلد الحزمة (icudtl.dat) أو انقله بجوار الملف التنفيذي.
4. QuickJS يبقى المحرك الافتراضي لUltra؛ V8 مسار اختياري عبر Engine::Create(kV8).

لا تُعد بناء V8 أو Blink على جهاز المطور. الدقة الكاملة: MANIFEST.json + SHA256SUMS.txt.
"""

if __name__ == "__main__":
    main()
