#!/usr/bin/env bash
# UCL Release Gate — Linux/Android symbolic footprint audit.
# Fails (exit 1) if the artifact references any GLIBC/GLIBCXX/CXXABI symbol
# newer than the MSV ceiling. Run on EVERY built artifact (bin + .so).
#
# Usage:
#   tools/audit-glibc-symbols.sh <artifact> <max-glibc> [max-glibcxx] [max-cxxabi]
# Example (Ultra stable, MSV Ubuntu 20.04 / Debian 11):
#   tools/audit-glibc-symbols.sh out/ultra_bin 2.31 3.4.28 1.3.12
set -euo pipefail

BIN="${1:?usage: audit-glibc-symbols.sh <artifact> <max-glibc> [max-glibcxx] [max-cxxabi]}"
MAX_GLIBC="${2:?max glibc, e.g. 2.31}"
MAX_GLIBCXX="${3:-3.4.28}"
MAX_CXXABI="${4:-1.3.12}"

if ! command -v objdump >/dev/null; then
  echo "ERROR: objdump not found (install binutils)" >&2; exit 2
fi

# Versioned undefined symbols only exist meaningfully after final ELF linking.
# Never turn missing files, .o/.a inputs or objdump failures into an empty PASS.
export LC_ALL=C
if [ ! -f "$BIN" ]; then
  echo "ERROR: artifact does not exist: $BIN" >&2; exit 2
fi
if ! command -v readelf >/dev/null; then
  echo "ERROR: readelf not found (install binutils)" >&2; exit 2
fi
if ! elf_header=$(readelf -h "$BIN" 2>&1); then
  echo "ERROR: not a readable ELF artifact: $BIN" >&2; exit 2
fi
if ! grep -Eq 'Type:[[:space:]]+(EXEC|DYN)([[:space:]]|$)' <<< "$elf_header" || \
   grep -Eq 'Type:[[:space:]]+REL([[:space:]]|$)' <<< "$elf_header"; then
  echo "ERROR: audit a final linked executable/shared library, not a static archive/object: $BIN" >&2; exit 2
fi
if ! symbol_table=$(objdump -T "$BIN" 2>&1); then
  echo "ERROR: cannot inspect dynamic symbols in $BIN (no MSV proof)" >&2; exit 2
fi

fail=0
report() {
  local label="$1" max="$2"; shift 2
  local symbols=("$@")
  if [ ${#symbols[@]} -eq 0 ]; then
    echo "PASS ${label}: artifact references no ${label} symbols"
    return
  fi
  local worst
  worst=$(printf '%s\n' "${symbols[@]}" | sort -Vu | tail -1)
  # sort -V: if max < worst, worst comes last -> max != worst comparison handles ordering
  if [ "$(printf '%s\n%s\n' "$max" "$worst" | sort -Vu | tail -1)" != "$max" ]; then
    echo "FAIL ${label}: artifact requires ${label}_${worst} (ceiling ${max})" >&2
    fail=1
  else
    echo "PASS ${label}: worst referenced ${worst} <= ceiling ${max}"
  fi
}

mapfile -t GLIBC_SYMS < <(printf '%s\n' "$symbol_table" | grep -oE 'GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?' | sed "s/GLIBC_//" | sort -Vu || true)
mapfile -t GLIBCXX_SYMS < <(printf '%s\n' "$symbol_table" | grep -oE 'GLIBCXX_[0-9]+\.[0-9]+(\.[0-9]+)?' | sed "s/GLIBCXX_//" | sort -Vu || true)
mapfile -t CXXABI_SYMS < <(printf '%s\n' "$symbol_table" | grep -oE 'CXXABI_[0-9]+\.[0-9]+(\.[0-9]+)?' | sed "s/CXXABI_//" | sort -Vu || true)

report GLIBC "$MAX_GLIBC" ${GLIBC_SYMS[@]+"${GLIBC_SYMS[@]}"}
report GLIBCXX "$MAX_GLIBCXX" ${GLIBCXX_SYMS[@]+"${GLIBCXX_SYMS[@]}"}
report CXXABI "$MAX_CXXABI" ${CXXABI_SYMS[@]+"${CXXABI_SYMS[@]}"}

if [ "$fail" -ne 0 ]; then
  echo "" >&2
  echo "MSV VIOLATION in $BIN" >&2
  echo "Fix options: build on the 20.04 sysroot, or link problem library statically/older." >&2
  echo "Offending GLIBC symbols:" >&2
  objdump -T "$BIN" | grep -E 'GLIBC_[0-9]' | sort -u >&2 || true
  exit 1
fi
echo "MSV GATE PASSED for $BIN"
