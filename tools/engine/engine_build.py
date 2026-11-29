#!/usr/bin/env python3
# Ultra Engine Build Pipeline — بناء المحرك (Blink/V8) **مرة واحدة**، معزول تمامًا عن
# بناء التطبيقات. gn/ninja/depot_tools/Torque/mksnapshot مسموحة هنا فقط (متطلبات upstream)،
# ولا تتسرب بأي شكل إلى UBuild أو `ultra build`.
#
# العزل:
#   * يعمل في ULTRA_ENGINE_DIR (افتراضي /home/user/ultra-engine) — خارج مستودع التطبيقات.
#   * لا يمس ~/.ultra (SDK/cache) ولا شجرة ultra-framework.
#   * كل مرحلة قابلة لإعادة التشغيل؛ الفشل صريح (exit ≠ 0) مع مسارات السجلات.
#
# المراحل: preflight → fetch → build → stage → status
# على مضيف دون موارد كافية، preflight يُرجع BLOCKED (exit 3) ولا يدّعي شيئًا.
import argparse, json, os, shutil, subprocess, sys, urllib.request, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOCK = json.loads((ROOT / "tools" / "engine" / "engine-lock.json").read_text(encoding="utf-8"))

def log(msg): print(f"[engine-build] {msg}")
def die(msg, code=2): print(f"[engine-build] ERROR: {msg}", file=sys.stderr); sys.exit(code)

def engine_dir():
    return Path(os.environ.get("ULTRA_ENGINE_DIR", "/home/user/ultra-engine"))

def mem_total_bytes():
    for line in open("/proc/meminfo"):
        if line.startswith("MemTotal"):
            return int(line.split()[1]) * 1024
    return 0

def disk_free_bytes(path):
    # استعلم عن أقرب أب موجود
    p = Path(path)
    while not p.exists():
        if p.parent == p: break
        p = p.parent
    du = shutil.disk_usage(p)
    return du.free

def cmd_preflight(args):
    req = LOCK["requirements"]
    checks = []
    def add(name, ok, detail, hard=True):
        checks.append({"name": name, "ok": bool(ok), "detail": detail, "hard": hard})
    ram = mem_total_bytes()
    add("ram_min", ram >= req["min_ram_gb"] * 2**30,
        f"total {ram/2**30:.1f} GB (min {req['min_ram_gb']} GB, recommended {req['recommended_ram_gb']} GB)")
    disk = disk_free_bytes(engine_dir())
    add("disk_min", disk >= req["min_disk_gb"] * 2**30,
        f"free {disk/2**30:.1f} GB at {engine_dir()} (min {req['min_disk_gb']} GB)")
    for tool in ("git", "python3", "gn", "ninja"):
        path = shutil.which(tool)
        detail = path or "MISSING"
        add(tool, bool(path), detail)
    try:
        ver = subprocess.run(["python3", "-c", "import sys;print(f'{sys.version_info.major}.{sys.version_info.minor}')"],
                             capture_output=True, text=True).stdout.strip()
        major, minor = (int(x) for x in ver.split("."))
        add("python_version", (major, minor) >= (3, 11), f"python3 {ver} (need >=3.11)")
    except Exception as e:
        add("python_version", False, str(e))
    hard_fail = [c for c in checks if c["hard"] and not c["ok"]]
    verdict = "BLOCKED" if hard_fail else "READY"
    out = {"verdict": verdict, "checks": checks,
           "note": "V8/Blink لم يُبنيا بعد على أي مضيف في هذا المشروع — PREPARED فقط (B1/B2)."}
    print(json.dumps(out, indent=2, ensure_ascii=False))
    return 0 if verdict == "READY" else 3

def _sparse_clone(repo, commit, dest, sparse_paths=None):
    dest = Path(dest)
    if dest.exists():
        die(f"refusing to touch existing directory: {dest} (delete manually or set ULTRA_ENGINE_DIR)")
    dest.parent.mkdir(parents=True, exist_ok=True)
    cmds = [["git", "clone", "--no-checkout", "--depth", "1", repo, str(dest)]]
    for c in cmds:
        r = subprocess.run(c)
        if r.returncode != 0: die(f"git clone failed for {repo}")
    if sparse_paths:
        r = subprocess.run(["git", "-C", str(dest), "sparse-checkout", "init", "--cone"])
        if r.returncode != 0: die("sparse-checkout init failed")
        r = subprocess.run(["git", "-C", str(dest), "sparse-checkout", "set"] + sparse_paths)
        if r.returncode != 0: die(f"sparse-checkout set failed for {sparse_paths}")
    # بعض git لا يقبل commit مباشرة مع --depth 1؛ fetch صريح ثم checkout
    r = subprocess.run(["git", "-C", str(dest), "fetch", "--depth", "1", "origin", commit])
    if r.returncode != 0:
        log("fetch of pinned commit failed; falling back to default-branch checkout of clone")
    r = subprocess.run(["git", "-C", str(dest), "checkout", "--detach", commit])
    if r.returncode != 0: die(f"checkout {commit} failed in {dest}")
    got = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if got != commit: die(f"pinned commit mismatch: expected {commit}, got {got}")
    return got

def cmd_fetch(args):
    dest_root = engine_dir()
    dest_root.mkdir(parents=True, exist_ok=True)
    v8 = LOCK["engine"]["v8"]
    blink = LOCK["engine"]["blink"]
    got_v8 = _sparse_clone(v8["repo"], v8["commit"], dest_root / "v8")
    log(f"v8 pinned @ {got_v8}")
    # Blink مصدر sparse داخل chromium/src
    got_blink = _sparse_clone(blink["repo"], blink["commit"], dest_root / "chromium",
                              ["third_party/blink/renderer"])
    log(f"blink(renderer) pinned @ {got_blink}")
    (dest_root / "engine-fetch.json").write_text(json.dumps({
        "v8": {"repo": v8["repo"], "commit": got_v8, "version": v8["version"]},
        "blink": {"repo": blink["repo"], "commit": got_blink, "path": blink["path"]},
        "fetched_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}, indent=2) + "\n")
    return 0

def cmd_build(args):
    # لا ننفذ أي بناء دون preflight READY — لا ندّعي نجاحًا على مضيف غير جاهز
    rc = cmd_preflight(args)
    if rc != 0:
        log("preflight BLOCKED/NOT-READY — لن يبدأ البناء. هذه النتيجة تُسجَّل كما هي.")
        return rc
    dest_root = engine_dir()
    out_v8 = dest_root / "out" / "Release"
    out_blink = dest_root / "out" / "blink"
    steps = [
        ["gn", "gen", str(out_v8), f"--root={dest_root}/v8",
         '--args=is_debug=false is_component_build=false v8_monolithic=true target_cpu="x64"'],
        ["ninja", "-C", str(out_v8), "v8_monolith", "torque", "mksnapshot"],
        ["gn", "gen", str(out_blink), f"--root={dest_root}/chromium",
         '--args=is_debug=false symbol_level=0 target_cpu="x64" blink_symbol_level=0'],
        ["ninja", "-C", str(out_blink), "blink_core", "blink_bindings", "gen"],
    ]
    for cmd in steps:
        log("$ " + " ".join(cmd))
        r = subprocess.run(cmd)
        if r.returncode != 0:
            die(f"engine build step failed (exit {r.returncode}): {' '.join(cmd)}", code=r.returncode)
    log("engine build finished — run: engine_build.py stage")
    return 0

def cmd_stage(args):
    dest_root = engine_dir()
    v8_lib = dest_root / "out" / "Release" / "obj" / "libv8_monolith.a"
    blink_root = dest_root / "out" / "blink"
    missing = [str(p) for p in (v8_lib,) if not p.is_file()]
    if not blink_root.is_dir(): missing.append(str(blink_root))
    if missing:
        die("engine artifacts missing — refusing to stage an SDK from nothing:\n  " + "\n  ".join(missing) +
            "\n(build did not run or did not finish on this host)")
    staging = Path(args.staging or (dest_root / "sdk-staging"))
    staging.mkdir(parents=True, exist_ok=True)
    shutil.copy2(v8_lib, staging / "libv8_monolith.a")
    for name in ("blink_core", "blink_bindings"):
        src_dir = blink_root / "obj" / "third_party" / "blink" / "renderer"
        if src_dir.is_dir():
            shutil.copytree(src_dir, staging / name, dirs_exist_ok=True)
    (staging / "ENGINE-STAGED.json").write_text(json.dumps({
        "v8_lib": str(staging / "libv8_monolith.a"),
        "blink_dir": str(staging),
        "staged_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}, indent=2) + "\n")
    log(f"staged engine artifacts -> {staging}")
    return 0

def cmd_status(args):
    dest_root = engine_dir()
    v8 = dest_root / "v8"; blink = dest_root / "chromium"
    out = {
        "engine_dir": str(dest_root),
        "v8_source": (v8 / ".git").exists(),
        "blink_source": (blink / ".git").exists(),
        "v8_monolith": (dest_root / "out" / "Release" / "obj" / "libv8_monolith.a").is_file(),
        "preflight_exit": None,
    }
    fetched = dest_root / "engine-fetch.json"
    if fetched.is_file(): out["fetch"] = json.loads(fetched.read_text(encoding="utf-8"))
    print(json.dumps(out, indent=2, ensure_ascii=False))
    return 0

def main():
    ap = argparse.ArgumentParser(description="Ultra Engine Build Pipeline (isolated from app builds)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("preflight").set_defaults(func=cmd_preflight)
    sub.add_parser("fetch").set_defaults(func=cmd_fetch)
    p = sub.add_parser("build"); p.set_defaults(func=cmd_build)
    p = sub.add_parser("stage"); p.add_argument("--staging", default=None); p.set_defaults(func=cmd_stage)
    sub.add_parser("status").set_defaults(func=cmd_status)
    args = ap.parse_args()
    return args.func(args)

if __name__ == "__main__":
    sys.exit(main())
