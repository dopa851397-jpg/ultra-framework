#!/usr/bin/env python3
# Ultra Web Engine SDK verifier — يتحقق من سلامة الحزمة بعد فك الضغط:
#   * sha256 للـ tarball نفسه (إن وُجد ملف .sha256 بجانبه أو مُرّر صراحة)
#   * تطابق كل ملف مذكور في MANIFEST.json مع مساهمته في SHA256SUMS.txt ومع بايteen فعلية
#   * وجود الحمولات الإلزامية (libv8_monolith.a · icudtl.dat · include/ultra_v8_c.h)
#   * نجاح الـ manifest من حيث البنية والمدخلات الحرجة (v8/blink.status/files/requires)
# يخرج 0 عند النجاح و1 عند أي فشل (لا نجاح ملوث).
#
# الاستخدام:
#   python3 tools/sdk/verify_sdk_artifact.py --artifact build/engine-sdk-dist/ultra-engine-sdk-linux-x64-*.tar.gz
#   python3 tools/sdk/verify_sdk_artifact.py --artifact path/to/extracted/dir
import argparse, hashlib, json, sys, tarfile, tempfile
from pathlib import Path

def log(m): print(f"[verify-engine-sdk] {m}")

REQUIRED = ["MANIFEST.json", "SHA256SUMS.txt", "lib/libv8_monolith.a", "icudtl.dat", "include/ultra_v8_c.h"]

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 22), b""):
            h.update(chunk)
    return h.hexdigest()

def fail(reasons):
    for r in reasons:
        print(f"FAIL: {r}", file=sys.stderr)
    print("VERIFY-ENGINE-SDK-RESULT=FAIL")
    sys.exit(1)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--artifact", required=True, help="tarball أو مجلد مفكك")
    ap.add_argument("--sha256", default=None, help="sha256 متوقع للـ tarball (اختياري؛ .sha256 بجواره يُقرأ إن وجد)")
    args = ap.parse_args()
    art = Path(args.artifact)
    reasons = []

    cleanup_needed = False
    td_obj = None
    if art.is_file():
        exp = args.sha256
        sidecar = art.with_suffix(art.suffix + ".sha256")
        if exp is None and sidecar.is_file():
            exp = sidecar.read_text(encoding="utf-8").split()[0].strip()
        if exp:
            got = sha256_file(art)
            log(f"tarball sha256={got} (expected={exp})")
            if got != exp:
                reasons.append(f"tarball sha256 mismatch: got {got}, want {exp}")
        td_obj = tempfile.TemporaryDirectory(prefix="ultra-engine-sdk-verify-", dir=str(art.parent))
        td = td_obj.name
        try:
            with tarfile.open(art) as tf:
                tf.extractall(td, filter="data")
        except Exception as e:  # noqa: BLE001
            fail([f"artifact unreadable/corrupt: {e}"])
        inner = [p for p in Path(td).iterdir() if p.is_dir()]
        if len(inner) != 1:
            fail([f"tarball must contain exactly one top-level dir, found {len(inner)}"])
        root = inner[0]
        cleanup_needed = True
    elif art.is_dir():
        root = art
    else:
        fail([f"artifact not found: {art}"])

    try:
        run_checks(root, reasons)
    finally:
        if cleanup_needed and td_obj is not None:
            td_obj.cleanup()

def run_checks(root, reasons):
    for req in REQUIRED:
        if not (root / req).is_file():
            reasons.append(f"required file missing: {req}")

    _body(root, reasons)

def _body(root, reasons):
    if reasons:
        fail(reasons)

    # 1) MANIFEST.json بنية + مفاتيح حرجة
    try:
        mani = json.loads((root / "MANIFEST.json").read_text(encoding="utf-8"))
        for key in ["engine_sdk_format", "v8", "blink", "files", "built_at", "consume_with", "glibc_min"]:
            if key not in mani:
                reasons.append(f"MANIFEST.json missing key: {key}")
        if "revision" not in mani.get("v8", {}):
            reasons.append("MANIFEST.json v8.revision missing")
        if mani.get("blink", {}).get("status") not in ("NOT_BUILT", "LINKED"):
            reasons.append(f"MANIFEST.json blink.status invalid: {mani.get('blink', {}).get('status')!r}")
        files = {f["path"]: f for f in mani.get("files", [])}
    except Exception as e:  # noqa: BLE001
        fail([f"MANIFEST.json unparsable: {e}"])

    # 2) تطابق كل ملف حمولة مع sha256 في الـ manifest + تغطية SHA256SUMS.txt
    sums = {}
    for line in (root / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        parts = line.split(None, 1)
        if len(parts) == 2:
            sums[parts[1].strip()] = parts[0].strip()
    for rel, meta in files.items():
        f = root / rel
        if not f.is_file():
            reasons.append(f"manifest lists missing file: {rel}")
            continue
        got = sha256_file(f)
        if got != meta["sha256"]:
            reasons.append(f"sha256 mismatch for {rel}")
        if sums.get(rel) != meta["sha256"]:
            reasons.append(f"SHA256SUMS.txt mismatch for {rel}")

    # 3) تغطية: كل ملف فعلي (عدا SHA256SUMS نفسه) يجب أن يكون في الـ manifest أو README/MANIFEST
    actual = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    declared = set(files) | {"SHA256SUMS.txt", "MANIFEST.json", "README.md"}
    extra = sorted(actual - declared)
    for e in extra:
        reasons.append(f"undeclared file in package: {e}")

    # 4) LICENSES غير فارغة
    lic = root / "LICENSES"
    if not lic.is_dir() or not any(lic.iterdir()):
        reasons.append("LICENSES/ missing or empty")

    if reasons:
        fail(reasons)
    log(f"v8={mani['v8']['version']}@{mani['v8']['revision'][:7]}  blink.status={mani['blink']['status']}  files={len(files)}")
    log("VERIFY-ENGINE-SDK-RESULT=PASS")
    sys.exit(0)

if __name__ == "__main__":
    main()
