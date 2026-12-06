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
import argparse, hashlib, json, os, shutil, sys, tarfile, urllib.request, time, re
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "sdk"))
from integrity import safe_relative, verify_files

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

def valid_package_id(value):
    return isinstance(value, str) and re.fullmatch(r"ultra-sdk-[A-Za-z0-9][A-Za-z0-9_.-]*", value) is not None


def validate_index_entry(pkg):
    if not valid_package_id(pkg.get("pkg_id")):
        die("unsafe SDK package id in registry")
    expected = "ultra-sdk-{}-{}-{}".format(pkg.get("sdk_version"), pkg.get("platform"), pkg.get("arch"))
    digest = pkg.get("sha256", "")
    if (pkg["pkg_id"] != expected or not isinstance(digest, str)
            or not re.fullmatch(r"[0-9a-f]{64}", digest)
            or pkg.get("file") != "blobs/" + digest + ".tar.gz"):
        die("invalid registry identity/content-addressed blob path")


def set_current(dest_root, sdk_id):
    current = dest_root / "current"
    temporary = dest_root / ("current.tmp-" + os.urandom(6).hex())
    os.symlink(sdk_id, temporary)
    try:
        os.replace(temporary, current)
    finally:
        if temporary.is_symlink(): temporary.unlink()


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
        if sha256_file(blob) != digest: die("content-addressed registry blob is corrupt")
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
    bad, checked = 0, 0
    for p in index["packages"]:
        if args.pkg_id and p["pkg_id"] != args.pkg_id: continue
        validate_index_entry(p)
        checked += 1
        blob = d / p["file"]
        if not blob.is_file():
            print(f"MISSING  {p['pkg_id']}  ({p['file']})"); bad += 1; continue
        got = sha256_file(blob)
        ok = got == p["sha256"]
        print(f"{'OK      ' if ok else 'CORRUPT '}{p['pkg_id']}  {got[:16]}…")
        if not ok: bad += 1
    if checked == 0:
        print("registry verify: no matching packages; nothing verified", file=sys.stderr)
        return 1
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
            members, names, total = [], set(), 0
            for member in tar:
                relative = safe_relative(member.name)
                if member.name in names: die("duplicate archive entry: " + member.name)
                names.add(member.name)
                if not member.isfile() and not member.isdir(): die("SDK archives allow only regular files/directories")
                total += member.size
                if member.size < 0 or total > 8 * 1024**3 or len(names) > 50000:
                    die("SDK archive exceeds extraction size/file-count limits")
                if relative.parts[0] != dest_root.name:
                    die("archive root does not match selected SDK id")
                members.append(member)
            for member in members:
                destination = tmp / member.name
                if member.isdir():
                    destination.mkdir(parents=True, exist_ok=True)
                else:
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    with tar.extractfile(member) as source, destination.open("xb") as target:
                        shutil.copyfileobj(source, target, 1 << 20)
                    destination.chmod(0o755 if member.mode & 0o111 else 0o644)
        extracted = tmp / dest_root.name
        sdk_json_path = extracted / "sdk.json"
        if not sdk_json_path.is_file(): die("tarball missing sdk.json")
        sdk_json = json.loads(sdk_json_path.read_text(encoding="utf-8"))
        expected = "ultra-sdk-{}-{}-{}".format(sdk_json.get("sdk_version"), sdk_json.get("platform"), sdk_json.get("arch"))
        if sdk_json.get("sdk_format") != 1 or expected != dest_root.name:
            die("SDK manifest identity/format does not match the selected package")
        _checked, bad = verify_files(extracted, sdk_json.get("files"), ignored=("sdk.json",))
        if bad: die("package failed integrity check: " + "; ".join(bad[:10]))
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
    validate_index_entry(pkg)
    sdk_id = pkg["pkg_id"]
    final_dir = dest_root / sdk_id
    if final_dir.is_symlink(): die("refusing SDK installation through a symlink")
    if final_dir.is_dir() and (final_dir / ".ultra-installed.json").is_file():
        receipt = json.loads((final_dir / ".ultra-installed.json").read_text())
        if receipt.get("sha256") != pkg["sha256"]:
            die("same-version SDK content changed; explicitly uninstall before replacing it")
        installed = json.loads((final_dir / "sdk.json").read_text())
        _checked, bad = verify_files(final_dir, installed.get("files"))
        if bad: die("installed SDK is corrupt: " + "; ".join(bad[:10]))
        set_current(dest_root, sdk_id)
        log(f"already installed and verified: {final_dir} (offline no-op)")
        return 0
    if final_dir.exists(): die("destination exists without a valid installation receipt; refusing to overwrite")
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
    set_current(dest_root, sdk_id)
    log(f"installed {sdk_id} -> {final_dir}")
    log(f"current -> {sdk_id}")
    return 0

def cmd_uninstall(args):
    if not valid_package_id(args.pkg_id): die("unsafe SDK package id")
    final_dir = Path(args.dest).expanduser() / args.pkg_id
    if not final_dir.is_dir() or final_dir.is_symlink(): die(f"not installed as a real SDK directory: {final_dir}")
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
    try:
        return args.func(args)
    except (ValueError, OSError, tarfile.TarError) as exc:
        die("registry operation failed: " + str(exc), 1)

if __name__ == "__main__":
    sys.exit(main())
