#!/usr/bin/env python3
# مزامنة اعتماديات V8 من ملف DEPS المثبّت — بلا depot_tools ولا CIPD ولا gclient.
# يقرأ /path/to/v8/DEPS حرفيًا (exec) ثم يستنسخ الاعتماديات المحددة في INCLUDE_PREFIXES
# فقط (بناء v8_monolith)، كل اعتماد بكـ commit المحدد في DEPS + rev-parse تحقق إلزامي.
# مكتمل القفل: أي commit آخر يُرفض. لا يُشغّل hooks (ليست مطلوبة لـ v8_monolith).
import argparse, hashlib, json, os, re, subprocess, sys, tarfile, shutil, urllib.request
from pathlib import Path

# الاعتماديات التي نستنسخها فعلاً لبناء v8_monolith على Linux (وليست شروطها منطبقة):
# اعتماديات GCS (ليست git): تحمل toolchain الرسمي المثبت في DEPS مع sha256 —
# ننزّلها كما هي ولا نستبدلها بأي شيء محلي.
GCS_INCLUDE = (
    "third_party/llvm-build/Release+Asserts",   # clang 24.0.0git الرسمي (host linux)
    "third_party/llvm-libclang",                # libclang للـ metagen (sha256 من DEPS)
)
INCLUDE_PREFIXES = (
    "build",                    # إعدادات GN الخاصة بـ Chromium (مطلوبة مطلقًا)
    "buildtools",               # gn/gni للويندوز… ومنها أدوات البناء الثنائية — نأخذ المصدر فقط
    "third_party/abseil-cpp",
    "third_party/icu",
    "third_party/zlib",
    "third_party/jinja2",       # Torque templates
    "third_party/markupsafe",
    "third_party/simdutf",
    "third_party/dragonbox/src",
    "third_party/fast_float/src",
    "third_party/fp16/src",
    "third_party/highway/src",
    "third_party/disarm/src",
    "third_party/fadec/src",
    "third_party/perfetto",
    "third_party/partition_alloc",
    # In-tree libc++ required by the V8 sandbox (use_safe_libcxx =
    # use_custom_libcxx && enable_safe_libcxx); system libstdc++ is NOT enough.
    "tools/clang",              # update.py — يتحقق gn من مطابقة إصدار clang الهرميتيكي
    "third_party/googletest/src",  # gtest_prod.h مطلوب من رؤوس base في البناء
    "third_party/llvm-libc/src",   # math.h وما شابه — مضمّنة عبر -I في قاعدة V8
    "third_party/libc++/src",
    "third_party/libc++abi/src",
    "third_party/libunwind/src",
)
# جهات خارج النطاق صراحة: benchmarks، test262، android، fuchsia، clang-format،
# boringssl (checkout_boringssl=false)، rust، libc++ hermetic (نستخدم libstdc++ النظام)، ninja (موجود).

def log(msg): print(f"[sync-v8] {msg}")
def die(msg, code=2): print(f"[sync-v8] ERROR: {msg}", file=sys.stderr); sys.exit(code)

def load_deps(deps_file):
    src = Path(deps_file).read_text(encoding="utf-8")
    g = {"Str": lambda s: s, "Var": lambda name: g["vars"][name]}
    exec(src, g)
    vars_d, deps = g["vars"], g["deps"]
    resolved = {}
    for path, ref in deps.items():
        entry = ref if isinstance(ref, dict) else {"url": ref}
        cond = entry.get("condition")
        dep_type = entry.get("dep_type", "git")
        if dep_type == "gcs":
            objects = []
            for obj in entry.get("objects", []):
                obj_cond = obj.get("condition")
                if obj_cond and not host_condition_matches(obj_cond):
                    continue
                objects.append(obj)
            resolved[path] = {"dep_type": "gcs", "bucket": entry.get("bucket"),
                              "objects": objects, "condition": cond}
            continue
        if dep_type == "cipd":
            resolved[path] = {"dep_type": "cipd", "packages": entry.get("packages", []),
                              "version": str(entry.get("version", "")),
                              "condition": cond, "vars": vars_d}
            continue
        url = str(entry.get("url", ""))
        for k, v in vars_d.items():
            url = url.replace("${%s}" % k, str(v))
        resolved[path] = {"dep_type": "git", "url": url, "condition": cond}
    return resolved

def host_condition_matches(cond):
    # نُقيّم فقط الشروط البسيطة المتعلقة بالمضيف الحالي (linux x64):
    c = cond.replace("host_os", "'linux'").replace("host_cpu", "'x64'")
    try:
        return bool(eval(c, {"__builtins__": {}}, {}))  # تعابير DEPS بسيطة: == و and/or
    except Exception:
        return False

def sync_gcs(path, bucket, objects, dest_root):
    url_base = f"https://storage.googleapis.com/{bucket}/"
    dest = Path(dest_root) / path
    dest.mkdir(parents=True, exist_ok=True)
    fetched = []
    for obj in objects:
        name = obj["object_name"]
        expected_sha = obj["sha256sum"]
        expected_size = obj.get("size_bytes")
        marker = dest / (".gcs-" + name.split("/")[-1] + ".sha256")
        if marker.is_file() and marker.read_text().strip() == expected_sha:
            log(f"ok  {path}/{name} (already synced, sha256 verified)")
            fetched.append({"object": name, "sha256": expected_sha, "cached": True})
            continue
        tmp = dest / (name.split("/")[-1])
        log(f"downloading GCS {bucket}/{name}")
        req = urllib.request.Request(url_base + name, headers={"User-Agent": "ultra-engine-sync"})
        with urllib.request.urlopen(req, timeout=600) as r, open(tmp, "wb") as f:
            shutil.copyfileobj(r, f)
        data = tmp.read_bytes()
        if expected_size is not None and len(data) != int(expected_size):
            die(f"size mismatch for {name}: {len(data)} != {expected_size}")
        digest = hashlib.sha256(data).hexdigest()
        if digest != expected_sha:
            die(f"sha256 mismatch for {name}: {digest} != {expected_sha}")
        if name.endswith(".tar.xz") or name.endswith(".tar.gz"):
            with tarfile.open(tmp) as tf:
                tf.extractall(dest)
            tmp.unlink()
        else:
            die(f"unsupported GCS object (not a tar): {name}")
        marker.write_text(digest + "\n")
        fetched.append({"object": name, "sha256": digest})
    return fetched

def parse_url_commit(url):
    m = re.match(r"^(https?://[^@]+)@([0-9a-f]{40})$", url)
    if not m: return None
    return m.group(1), m.group(2)

def clone_at(repo, commit, dest):
    dest = Path(dest)
    if dest.exists():
        got = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"],
                             capture_output=True, text=True).stdout.strip()
        if got == commit:
            log(f"ok  {dest} (already at pinned commit)")
            return True
        die(f"{dest} exists but HEAD={got} != pinned {commit} — refusing to touch (use a fresh engine dir)")
    dest.parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run(["git", "init", str(dest)], capture_output=True)
    if r.returncode != 0: die(f"git init failed for {dest}")
    subprocess.run(["git", "-C", str(dest), "remote", "add", "origin", repo], check=True)
    r = subprocess.run(["git", "-C", str(dest), "fetch", "--depth", "1", "origin", commit])
    if r.returncode != 0: die(f"fetch {commit} from {repo} failed")
    subprocess.run(["git", "-C", str(dest), "checkout", "--detach", "FETCH_HEAD"], check=True,
                   stdout=subprocess.DEVNULL)
    got = subprocess.run(["git", "-C", str(dest), "rev-parse", "HEAD"],
                         capture_output=True, text=True).stdout.strip()
    if got != commit: die(f"pinned commit mismatch at {dest}: {got} != {commit}")
    log(f"ok  {dest} @ {commit[:12]}")
    return True

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--v8-dir", default="/home/user/ultra-prep/v8")
    ap.add_argument("--report", default=None, help="write JSON report of fetched deps")
    args = ap.parse_args()
    v8 = Path(args.v8_dir)
    deps_file = v8 / "DEPS"
    if not deps_file.is_file(): die(f"DEPS not found: {deps_file}")
    resolved = load_deps(deps_file)
    fetched = {}
    skipped = []
    for path, entry in sorted(resolved.items()):
        if path not in INCLUDE_PREFIXES and path not in GCS_INCLUDE:
            skipped.append(path); continue
        if entry["dep_type"] == "gcs":
            if not entry["objects"]:
                skipped.append(path + " (no host-matching GCS objects)"); continue
            got = sync_gcs(path, entry["bucket"], entry["objects"], v8)
            fetched[path] = {"dep_type": "gcs", "bucket": entry["bucket"], "objects": got}
            log(f"ok  {path} (GCS, sha256-verified)")
            continue
        url = entry["url"]
        parsed = parse_url_commit(url)
        if not parsed: die(f"dependency {path} has unparseable URL (expected <repo>@<40-hex>): {url!r} — likely CIPD package; gn must be provided externally (we built it from source)")
        repo, commit = parsed
        clone_at(repo, commit, v8 / path)
        fetched[path] = {"repo": repo, "commit": commit}
    if args.report:
        Path(args.report).write_text(json.dumps(fetched, indent=2, ensure_ascii=False) + "\n")
    log(f"fetched {len(fetched)} dependencies; skipped {len(skipped)} (out of scope)")
    return 0

if __name__ == "__main__":
    sys.exit(main())
