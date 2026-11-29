#!/usr/bin/env bash
# Ultra V8 Engine — بناء أداة l1_audit وربطها بسلسلة Clang الهرميتيكية من شجرة V8.
# الاستخدام: tools/engine/build_l1_audit.sh [v8_root] [out_binary]
#   v8_root   — جذر شجرة V8 المبنية (افتراضي: $V8_ROOT أو /home/user/ultra-prep/v8)
#   out_binary — مسار الملف التنفيذي الناتج (افتراضي: build/l1_audit)
# ملاحظة: requires run first build_v8core.sh (v8_ultra/core/build/libultra_v8core.a).
set -euo pipefail
V8_ROOT="${1:-${V8_ROOT:-/home/user/ultra-prep/v8}}"
OUT="${2:-build/l1_audit}"
LLVM_BIN="$V8_ROOT/third_party/llvm-build/Release+Asserts/bin"
[ -x "$LLVM_BIN/clang++" ] || { echo "error: hermetic clang++ missing at $LLVM_BIN" >&2; exit 2; }
[ -f "$V8_ROOT/out/Release/obj/libv8_monolith.a" ] || { echo "error: v8 monolith missing — V8 must be built first" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CORE_A="$ROOT/v8_ultra/core/build/libultra_v8core.a"
[ -f "$CORE_A" ] || { echo "error: $CORE_A missing — run tools/engine/build_v8core.sh first" >&2; exit 2; }
mkdir -p "$(dirname "$OUT")"

"$LLVM_BIN/clang++" -std=c++20 -O2 -g0 -fno-omit-frame-pointer \
  -nostdinc++ -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE \
  -D_LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS -D_LIBCXXABI_DISABLE_VISIBILITY_ANNOTATIONS \
  -D_LIBCPP_INSTRUMENTED_WITH_ASAN=0 \
  -isystem "$V8_ROOT/third_party/libc++/src/include" \
  -isystem "$V8_ROOT/third_party/libc++abi/src/include" \
  -I "$V8_ROOT/buildtools/third_party/libc++" \
  -I "$ROOT/v8_ultra/core/include" \
  "$ROOT/tools/engine/l1_audit.cpp" \
  -B"$LLVM_BIN" -fuse-ld=lld \
  "$CORE_A" \
  "$V8_ROOT/out/Release/obj/libv8_monolith.a" \
  "$V8_ROOT/out/Release/obj/third_party/icu/libicui18n.a" \
  "$V8_ROOT/out/Release/obj/third_party/icu/libicuuc.a" \
  "$V8_ROOT/out/Release/obj/buildtools/third_party/libc++/libc++.a" \
  "$V8_ROOT/out/Release/obj/buildtools/third_party/libc++abi/libc++abi.a" \
  -ldl -lpthread -lm \
  -o "$OUT"
echo "built: $OUT"
echo "run with: ULTRA_ICU_DATA_DIR=$V8_ROOT/out/Release $OUT"
