#!/usr/bin/env python3
# Ultra Artifact Registry — مستودع المحتوى الموجه (content-addressed) لحزم SDK.
#
# التصميم:
#   * المستودع = مجلد (محلي اليوم؛ http(s) للتنزيل مدعوم في install عبر urllib + استئناف).
#     لا خادم مستضاف في هذا التقرير — النشر هو قرار نشر (registry/README.md يوثق كيف).
#   * index.json: قائمة المدخلات {pkg_id, file, sha256, size, sdk_format, platform, arch,
#     sdk_version, created_utc}. الإضافة تُعاد حساب البصمات على القرص — لا ثقة بملف.شكّل.
#   * التثبيت: تنزيل/نسخ → التحقق من sdk.json داخليًا (sha256 لكل ملف) → نقل ذري إلى
#     <ULTRA_HOME>/sdk/<id>/ → كتابة .ultra-installed.json (إثبات تثبيت نظيف) → current → <id>.
#   * لا أسرار تُرسل لأي خادم: لا ملفات مشاريع، لا tokens، لا env. (التنصيب من http يرسل
#     فقط طلبات GET عامة.) التنزيل عبر file:// يعمل دون شبكة — offline كامل بعد التجهيز.
#
# الاستخدام:
#   registry.py init <dir>
#   registry.py add <dir> <sdk.tar.gz>              # يضيف بصمة sha256 + يفهرس
#   registry.py list <dir>                          # ما هو متاح
#   registry.py verify <dir> [--pkg-id ID]          # تحقق بصمات كل حزمة في المستودع
#   registry.py install --from <dir|URL> <platform> [--dest DIR] [--version V]
#   registry.py uninstall <dest> <pkg-id>
import argparse, hashlib, json, os, shutil, sys, tarfile, urllib.request, time
from pathlib import Path

INDEX = "index.json"

def log(msg): print(f"[registry] {msg}")
def die(msg, code=2): print(f"[registry] ERROR: {msg}", file=sys.stderr); sys.exit(code)

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()

def load_index(reg_dir):
    p = Path(reg_dir) / INDEX
    if not p.is_file(): return {"format": 1, "packages": []}
    with open(p, encoding="utf-8") as f: return json.load(f)

def save_index(reg_dir, index):
    p = Path(reg_dir) / INDEX
    tmp = p.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(index, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    os.replace(tmp, p)

def cmd_init(args):
    d = Path(args.dir); d.mkdir(parents=True, exist_ok=True)
    if (d / INDEX).exists(): log(f"registry already initialised at {d}")
    else: save_index(d, {"format": 1, "packages": []}); log(f"registry initialised at {d}")
    (d / "blobs").mkdir(exist_ok=True)
    return 0

def parse_sdk_filename(name):
    # ultra-sdk-<ver>-<platform>-<arch>.tar.gz
    base = name[:-len(".tar.gz")] if name.endswith(".tar.gz") else name
    parts = base.split("-")
    if len(parts) < 5 or parts[0] != "ultra" or parts[1] != "sdk":
        die(f"unrecognised SDK package name: {name} (expected ultra-sdk-<ver>-<platform>-<arch>.tar.gz)")
    arch = parts[-1]; plat = parts[-2]; ver = "-".join(parts[2:-2])
    return ver, plat, arch

def cmd_add(args):
    d = Path(args.dir); index = load_index(d)
    src = Path(args.pkg)
    if not src.is_file(): die(f"package not found: {src}")
    name = src.name
    ver, plat, arch = parse_sdk_filename(name)
    digest = sha256_file(src)
    blob = d / "blobs" / f"{digest}.tar.gz"
    if blob.exists():
        log(f"blob already present ({digest[:16]}…) — reusing (content-addressed)")
    else:
        shutil.copy2(src, blob)
    # sdk.json داخل الحزمة — اقرأه من الأرشيف للتحقق من صحة البنية قبل الفهرسة
    with tarfile.open(blob) as tar:
        member = next((m for m in tar.getmembers() if m.name.endswith("/sdk.json")), None)
        if member is None: die("package has no sdk.json — refusing to index")
        sdk_json = json.load(tar.extractfile(member))
    if sdk_json.get("sdk_version") != ver or sdk_json.get("platform") != plat or sdk_json.get("arch") != arch:
        die(f"sdk.json metadata mismatch vs filename ({ver}/{plat}/{arch}) — refusing to index")
    pkg = {"pkg_id": f"ultra-sdk-{ver}-{plat}-{arch}", "file": f"blobs/{digest}.tar.gz",
           "sha256": digest, "size": blob.stat().st_size, "sdk_format": sdk_json.get("sdk_format", 1),
           "platform": plat, "arch": arch, "sdk_version": ver,
           "created_utc": sdk_json.get("built_utc", ""), "components": sdk_json.get("components", {})}
    index["packages"] = [p for p in index["packages"] if p["pkg_id"] != pkg["pkg_id"]] + [pkg]
    index["packages"].sort(key=lambda p: (p["sdk_version"], p["platform"], p["arch"]))
    save_index(d, index)
    log(f"added {pkg['pkg_id']} ({pkg['size']:,} bytes, sha256 {digest[:16]}…)")
    print(json.dumps(pkg, indent=2, ensure_ascii=False))
    return 0

def cmd_list(args):
    index = load_index(args.dir)
    for p in index["packages"]:
        print(f"{p['pkg_id']:36} {p['size']:>12,} B  {p['sdk_version']:8} {p['platform']}/{p['arch']}")
    return 0

def cmd_verify(args):
    d = Path(args.dir); index = load_index(d)
    bad = 0
    for p in index["packages"]:
        if args.pkg_id and p["pkg_id"] != args.pkg_id: continue
        blob = d / p["file"]
        if not blob.is_file():
            print(f"MISSING  {p['pkg_id']}  ({p['file']})"); bad += 1; continue
        got = sha256_file(blob)
        ok = got == p["sha256"]
        print(f"{'OK      ' if ok else 'CORRUPT '}{p['pkg_id']}  {got[:16]}…")
        if not ok: bad += 1
    return 1 if bad else 0

def _download(url, dest, expected_sha256):
    """تنزيل http(s) مع استئناف (Range) وتحقق sha256. لا أسرار — GET عام فقط."""
    resume_at = dest.stat().st_size if dest.exists() else 0
    req = urllib.request.Request(url)
    if resume_at: req.add_header("Range", f"bytes={resume_at}-")
    try:
        with urllib.request.urlopen(req, timeout=60) as resp:
            mode = "ab" if (resume_at and resp.status == 206) else "wb"
            with open(dest, mode) as f:
                shutil.copyfileobj(resp, f, 1 << 20)
    except Exception as e:
        die(f"download failed from {url}: {e}")
    got = sha256_file(dest)
    if got != expected_sha256:
        die(f"checksum mismatch after download: expected {expected_sha256}, got {got} — refusing to install")

def _local_source(reg_dir_or_url, pkg):
    return (reg_dir_or_url.rstrip("/") + "/" + pkg["file"]) if reg_dir_or_url.startswith(("http://", "https://")) else str(Path(reg_dir_or_url) / pkg["file"])

def _extract_and_verify(blob, dest_root):
    tmp = dest_root.with_name(dest_root.name + ".tmp-" + os.urandom(4).hex())
    if tmp.exists(): shutil.rmtree(tmp)
    tmp.mkdir(parents=True)
    try:
        with tarfile.open(blob) as tar:
            root_members = {m.name.split("/")[0] for m in tar.getmembers() if m.name}
            if len(root_members) != 1: die("tarball must contain exactly one top-level directory")
            tar.extractall(tmp, filter="data")
        extracted = tmp / next(iter(root_members))
        sdk_json_path = extracted / "sdk.json"
        if not sdk_json_path.is_file(): die("tarball missing sdk.json")
        sdk_json = json.loads(sdk_json_path.read_text(encoding="utf-8"))
        # تحقق بصمات كل ملف مسجل في sdk.json — لا ملفات مطفية
        bad = []
        seen = set()
        for rel, meta in sdk_json["files"].items():
            f = extracted / rel
            seen.add(rel)
            if not f.is_file(): bad.append((rel, "missing")); continue
            if sha256_file(f) != meta["sha256"]: bad.append((rel, "sha256 mismatch"))
        extra = [str(p.relative_to(extracted)) for p in extracted.rglob("*") if p.is_file()
                 and str(p.relative_to(extracted)) not in seen and p.name != "sdk.json"]
        for rel in extra: bad.append((rel, "unregistered file in package"))
        if bad: die("package failed integrity check: " + "; ".join(f"{r}: {w}" for r, w in bad[:10]))
        os.replace(extracted, dest_root)
        return sdk_json
    finally:
        if tmp.exists(): shutil.rmtree(tmp, ignore_errors=True)

def cmd_install(args):
    dest_root = Path(args.dest).expanduser()
    plat = args.platform
    src = args.from_
    if src.startswith(("http://", "https://")):
        # يجب أن يكون index.json متاحًا عبر نفس الأساس
        idx_url = src.rstrip("/") + "/index.json"
        try:
            with urllib.request.urlopen(idx_url, timeout=30) as resp:
                index = json.load(resp)
        except Exception as e:
            die(f"cannot fetch {idx_url}: {e}")
    else:
        index = load_index(src)
    candidates = [p for p in index["packages"] if p["platform"] == plat]
    if args.arch: candidates = [p for p in candidates if p["arch"] == args.arch]
    if args.version: candidates = [p for p in candidates if p["sdk_version"] == args.version]
    if not candidates: die(f"no SDK for platform={plat} arch={args.arch or '*'} version={args.version or '*'} in {src}")
    pkg = sorted(candidates, key=lambda p: p["sdk_version"])[-1]
    sdk_id = pkg["pkg_id"]
    final_dir = dest_root / sdk_id
    if final_dir.is_dir() and (final_dir / ".ultra-installed.json").is_file():
        log(f"already installed: {final_dir} (offline no-op)")
        return 0
    download_to = dest_root / ".downloads" / (sdk_id + ".tar.gz")
    download_to.parent.mkdir(parents=True, exist_ok=True)
    url = _local_source(src, pkg)
    if src.startswith(("http://", "https://")):
        _download(url, download_to, pkg["sha256"])
    else:
        src_blob = Path(url)
        if not src_blob.is_file(): die(f"registry blob missing: {src_blob}")
        if sha256_file(src_blob) != pkg["sha256"]: die(f"registry blob corrupt: {src_blob}")
        if download_to.exists(): download_to.unlink()
        shutil.copy2(src_blob, download_to)
    sdk_json = _extract_and_verify(download_to, final_dir)
    download_to.unlink()
    (final_dir / ".ultra-installed.json").write_text(json.dumps({
        "pkg_id": sdk_id, "installed_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "sha256": pkg["sha256"], "source": src, "sdk_format": sdk_json.get("sdk_format", 1)}, indent=2) + "\n")
    # current → الإصدار المثبت
    current = dest_root / "current"
    tmp_link = dest_root / "current.tmp-link"
    if tmp_link.exists() or tmp_link.is_symlink(): tmp_link.unlink()
    os.symlink(sdk_id, tmp_link)
    os.replace(tmp_link, current)
    log(f"installed {sdk_id} -> {final_dir}")
    log(f"current -> {sdk_id}")
    return 0

def cmd_uninstall(args):
    final_dir = Path(args.dest).expanduser() / args.pkg_id
    if not final_dir.is_dir(): die(f"not installed: {final_dir}")
    shutil.rmtree(final_dir)
    current = Path(args.dest).expanduser() / "current"
    if current.is_symlink() and os.readlink(current) == args.pkg_id: current.unlink()
    log(f"uninstalled {args.pkg_id}")
    return 0

def main():
    ap = argparse.ArgumentParser(description="Ultra SDK artifact registry (local dir or https)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("init"); p.add_argument("dir"); p.set_defaults(func=cmd_init)
    p = sub.add_parser("add"); p.add_argument("dir"); p.add_argument("pkg"); p.set_defaults(func=cmd_add)
    p = sub.add_parser("list"); p.add_argument("dir"); p.set_defaults(func=cmd_list)
    p = sub.add_parser("verify"); p.add_argument("dir"); p.add_argument("--pkg-id", default=None); p.set_defaults(func=cmd_verify)
    p = sub.add_parser("install")
    p.add_argument("platform"); p.add_argument("--from", dest="from_", required=True)
    p.add_argument("--dest", default=os.path.expanduser("~/.ultra/sdk"))
    p.add_argument("--version", default=None); p.add_argument("--arch", default=None)
    p.set_defaults(func=cmd_install)
    p = sub.add_parser("uninstall"); p.add_argument("pkg_id")
    p.add_argument("--dest", default=os.path.expanduser("~/.ultra/sdk")); p.set_defaults(func=cmd_uninstall)
    args = ap.parse_args()
    return args.func(args)

if __name__ == "__main__":
    sys.exit(main())
