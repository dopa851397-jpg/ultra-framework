#!/usr/bin/env bash
# Ultra verification gates — one reproducible entry point for the native suites,
# the sanitizer runs and the Python build/compiler/SDK suites.
#
#   tools/testing/run_gates.sh [plain|asan|tsan|python|all] [--evidence-dir DIR]
#
# Every native run goes through UBuild (tools/uboot/uboot.py). The sanitizer
# modes do not change UBuild: they put a g++/gcc wrapper that appends the
# sanitizer flags in front of PATH and build into a separate output directory.
#
# Not covered here (they need a display server / GPU driver / packaged SDK):
#   upal_tests, gfxvulkan_tests   — X11 (Xvfb), Wayland compositor, Vulkan driver
#   tests/sdk/sdk_flow_test.sh    — needs registry/blobs/*.tar.gz, which git does not carry
# A gate that cannot provision its fixture must not be reported as a pass; the
# CI workflow runs the first two, and the SDK flow is documented in
# docs/ULTRA-PHASE2-VERIFICATION-2026-12-03.md.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PY="${PYTHON:-python3}"
MODE="all"
EVIDENCE=""
while [ $# -gt 0 ]; do
  case "$1" in
    plain|asan|tsan|python|all) MODE="$1"; shift ;;
    --evidence-dir) EVIDENCE="${2:-}"; shift 2 ;;
    -h|--help) sed -n '2,16p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

PLAIN_SUITES="core_tests gfx_tests js_tests ucl_tests runtime_tests runtime_regression_tests runtime_security_tests net_tests webrt_tests runtime_fuzz_tests engine_html_tests"
TSAN_SUITES="core_tests net_tests runtime_tests webrt_tests"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"
TIMEOUT="${TEST_TIMEOUT:-1500}"

# OpenSSL headers are required by net_ultra/webrt_ultra. Hosts without
# libssl-dev can point ULTRA_DEPS_OPENSSL at a local prefix (include/ + lib64/).
if ! echo '#include <openssl/ssl.h>' | g++ -E -x c++ - >/dev/null 2>&1; then
  DEPS="${ULTRA_DEPS_OPENSSL:-/home/user/ultra-deps/openssl}"
  if [ -f "$DEPS/include/openssl/ssl.h" ]; then
    export CPATH="$DEPS/include${CPATH:+:$CPATH}"
    for d in "$DEPS/lib64" "$DEPS/lib"; do
      [ -d "$d" ] && export LIBRARY_PATH="$d${LIBRARY_PATH:+:$LIBRARY_PATH}" && break
    done
    echo "[gates] OpenSSL headers: using $DEPS"
  else
    echo "[gates] OpenSSL headers not found; net/webrt suites will fail to build." >&2
    echo "[gates] set ULTRA_DEPS_OPENSSL to a prefix that has include/openssl/ssl.h" >&2
  fi
fi

FAILED=0
note() { echo "[gates] $*"; }
fail() { echo "[gates] FAIL: $*" >&2; FAILED=1; }

summary() { # summary <report.json> <label>
  "$PY" - "$1" "$2" <<'EOF' || return 1
import json, sys
report, label = sys.argv[1], sys.argv[2]
r = json.load(open(report))
print(f"[gates] {label}: passed={r['passed']} partial={r['partial']} skipped={r['skipped']} failed={r['failed']}")
for t in r["tests"]:
    tail = (t.get("stderr_tail") or []) + (t.get("stdout_tail") or [])
    last = tail[-1][:120] if tail else ""
    print(f"[gates]   {t['name']:<26} {t['status']:<7} exit={t['exit']} {t['duration_s']}s  {last}")
sys.exit(0 if r["failed"] == 0 and r["skipped"] == 0 and r["partial"] == 0 else 1)
EOF
}

run_native() { # run_native <label> <out-dir> <suites...>
  local label="$1" out="$2"; shift 2
  note "$label: building and running: $*"
  if ! "$PY" "$ROOT/tools/uboot/uboot.py" --jobs "$JOBS" --out "$out" --test-timeout "$TIMEOUT" \
        --fail-on-skip test "$@"; then
    fail "$label (uboot exit non-zero)"
  fi
  if [ -f "$out/test-report.json" ]; then
    summary "$out/test-report.json" "$label" || fail "$label (report not clean)"
  else
    fail "$label (no test-report.json)"
  fi
}

sanitizer_wrapper() { # sanitizer_wrapper <dir> <flags>
  mkdir -p "$1"
  for cc in g++ gcc; do
    local real
    real="$(command -v "$cc")" || { echo "[gates] $cc not found" >&2; exit 2; }
    cat > "$1/$cc" <<EOF
#!/bin/sh
exec $real "\$@" $2
EOF
    chmod +x "$1/$cc"
  done
}

if [ "$MODE" = plain ] || [ "$MODE" = all ]; then
  run_native plain "${OUT_PLAIN:-$ROOT/build}" $PLAIN_SUITES
fi

if [ "$MODE" = asan ] || [ "$MODE" = all ]; then
  W="$(mktemp -d /tmp/ultra-san-asan.XXXXXX)"
  sanitizer_wrapper "$W" "-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g"
  export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:strict_string_checks=1:detect_stack_use_after_return=1}"
  export UBSAN_OPTIONS="${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}"
  PATH="$W:$PATH" run_native "asan+ubsan+lsan" "${OUT_ASAN:-/tmp/ultra-build-asan}" $PLAIN_SUITES
  rm -rf "$W"
fi

if [ "$MODE" = tsan ] || [ "$MODE" = all ]; then
  W="$(mktemp -d /tmp/ultra-san-tsan.XXXXXX)"
  sanitizer_wrapper "$W" "-fsanitize=thread -fno-omit-frame-pointer -g"
  export TSAN_OPTIONS="${TSAN_OPTIONS:-halt_on_error=1:second_deadlock_stack=1}"
  PATH="$W:$PATH" run_native tsan "${OUT_TSAN:-/tmp/ultra-build-tsan}" $TSAN_SUITES
  rm -rf "$W"
fi

if [ "$MODE" = python ] || [ "$MODE" = all ]; then
  for suite in ubuild compiler sdk; do
    note "python: tests/$suite"
    if "$PY" -m unittest discover -s "$ROOT/tests/$suite" -v > "/tmp/ultra-gates-py-$suite.log" 2>&1; then
      note "python tests/$suite: $(grep -E '^Ran [0-9]+ tests' "/tmp/ultra-gates-py-$suite.log" | tail -1) — OK"
    else
      fail "python tests/$suite (see /tmp/ultra-gates-py-$suite.log)"
      tail -20 "/tmp/ultra-gates-py-$suite.log" >&2
    fi
  done
fi

if [ "$FAILED" -eq 0 ]; then
  note "all requested gates passed (mode=$MODE)"
else
  note "one or more gates failed (mode=$MODE)"
fi
exit "$FAILED"
