"""Fail-closed local SDK file integrity (hashes are NOT publisher signatures)."""
import hashlib
from pathlib import Path, PurePosixPath
import re


def safe_relative(value):
    if (not isinstance(value, str) or not value or len(value) > 4096
            or "\\" in value or ":" in value or any(ord(c) < 32 or ord(c) == 127 or 0xD800 <= ord(c) <= 0xDFFF for c in value)
            or any(len(part.encode("utf-8", errors="surrogatepass")) > 255 for part in value.split("/"))):
        raise ValueError("invalid package-relative path")
    path = PurePosixPath(value)
    if path.is_absolute() or any(part in ("", ".", "..") for part in value.split("/")):
        raise ValueError("package path must not be absolute or contain dot segments")
    return path


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def verify_files(root, files, ignored=("sdk.json", ".ultra-installed.json")):
    root = Path(root).resolve()
    if not isinstance(files, dict) or not files:
        return 0, ["SDK manifest must declare a nonempty file map"]
    errors = []
    for relative, metadata in files.items():
        try:
            safe_relative(relative)
        except ValueError as exc:
            errors.append(f"invalid manifest path {relative!r}: {exc}")
            continue
        if (not isinstance(metadata, dict) or not isinstance(metadata.get("sha256"), str)
                or not re.fullmatch(r"[0-9a-f]{64}", metadata["sha256"])
                or type(metadata.get("size")) is not int or metadata["size"] < 0):
            errors.append(f"invalid size/hash metadata: {relative}")
            continue
        candidate = root
        linked = False
        for part in safe_relative(relative).parts:
            candidate = candidate / part
            linked = linked or candidate.is_symlink()
        if linked or root not in candidate.resolve().parents:
            errors.append(f"links/escaping paths are not allowed in SDK payload: {relative}")
        elif not candidate.is_file():
            errors.append(f"missing file: {relative}")
        elif candidate.stat().st_size != metadata["size"] or sha256_file(candidate) != metadata["sha256"]:
            errors.append(f"size/sha256 mismatch: {relative}")
    for candidate in root.rglob("*"):
        relative = candidate.relative_to(root).as_posix()
        if candidate.is_symlink():
            errors.append(f"symlink is not allowed: {relative}")
        elif candidate.is_file() and relative not in files and relative not in ignored:
            errors.append(f"unregistered file: {relative}")
    return len(files), errors
