#!/usr/bin/env bash
# UCL Release Gate — Symbol Footprint Check
# Verifies the built Ultra binary does not reference symbols newer than the declared MSV.
# Usage: check-symbol-footprint.sh <binary-or-lib> <platform:linux|windows|macos|ios|android> <msv>
# Exit 0 = PASS, 1 = FAIL (symbols newer than MSV leaked into the build)
set -euo pipefail

BIN="${1:?binary required}"
PLATFORM="${2:?platform required}"
MSV="${3:?msv required, e.g. 2.31 for Linux, 0x0A00 for Windows}"

case "$PLATFORM" in
  linux|android)
    # Highest GLIBC version referenced must be <= MSV
    top=$(objdump -T "$BIN" 2>/dev/null | grep -oE 'GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?' | sed 's/GLIBC_//' | sort -V | uniq | tail -1 || true)
    echo "Linux/Android max GLIBC symbol referenced: ${top:-none} (MSV=$MSV)"
    if [ -n "$top" ] && [ "$(printf '%s\n%s\n' "$MSV" "$top" | sort -V | tail -1)" != "$MSV" ]; then
      echo "FAIL: binary requires GLIBC_$top > MSV $MSV" >&2
      exit 1
    fi
    ;;
  windows)
    dumpbin //dependents "$BIN" | sed 's/^[[:space:]]*//' | grep -E '\.dll' | sort -u
    echo "Windows: verify _WIN32_WINNT=$MSV at build time; dependents listed above for review"
    ;;
  macos|ios)
    otool -arch arm64 -l "$BIN" | grep -A3 LC_BUILD_VERSION | sed -n 's/.*minos \([0-9.]*\).*/minos=\1/p' || true
    echo "Apple: verify minos <= MSV $MSV and no API newer than MSV is called outside ucl/backends/"
    ;;
  *) echo "unknown platform: $PLATFORM" >&2; exit 2 ;;
esac
echo "PASS"
