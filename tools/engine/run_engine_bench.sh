#!/bin/bash
# قياس مقارنة QuickJS/V8 على نفس المضيف والسيناريو.
# يبني bench_engines (يربط V8 إن توفّرت أرشيفاته، وإلا QuickJS-فقط) ثم يشغّل الطلبات.
# الاستخدام: tools/engine/run_engine_bench.sh [quickjs|v8|both]
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
V8_ROOT="${V8_ROOT:-/home/user/ultra-prep/v8}"
OUT_DIR="${OUT_DIR:-$ROOT/build/bench}"
MODE="${1:-both}"
mkdir -p "$OUT_DIR"

COMMON_SRCS=("$ROOT/tools/engine/bench_engines.cpp")
COMMON_LIBS=("$ROOT/build/v8_ultra/libv8_ultra.a" "$ROOT/build/js_ultra/libjs_ultra.a" "$ROOT/build/quickjs/libquickjs.a" "$ROOT/build/ucl/libucl.a" "$ROOT/build/ultra_core/libultra_core.a")
V8_CORE="$ROOT/v8_ultra/core/build/libultra_v8core.a"
MONOLITH="$V8_ROOT/out/Release/obj/libv8_monolith.a"

echo "[bench] building bench_engines…"
if [[ -f "$V8_CORE" && -f "$MONOLITH" ]]; then
  echo "[bench] V8 archives present — building dual-engine binary"
  "$V8_ROOT/third_party/llvm-build/Release+Asserts/bin/clang++" -std=c++20 -O2 -I "$ROOT/js/include" -I "$ROOT/core/include" -I "$ROOT/third_party/quickjs" \
    -B"$V8_ROOT/third_party/llvm-build/Release+Asserts/bin" -fuse-ld=lld \
    "${COMMON_SRCS[@]}" -Wl,--whole-archive "${COMMON_LIBS[0]}" -Wl,--no-whole-archive "${COMMON_LIBS[@]:1}" "$V8_CORE" "$MONOLITH" \
    "$V8_ROOT/out/Release/obj/third_party/icu/libicui18n.a" "$V8_ROOT/out/Release/obj/third_party/icu/libicuuc.a" \
    "$V8_ROOT/out/Release/obj/buildtools/third_party/libc++/libc++.a" "$V8_ROOT/out/Release/obj/buildtools/third_party/libc++abi/libc++abi.a" \
    "$ROOT/build/quickjs/libquickjs.a" -ldl -lpthread -lm -o "$OUT_DIR/bench_engines"
  V8_LINKED=1
else
  echo "[bench] V8 archives MISSING — QuickJS-only binary (v8 path will report not linked)"
  g++ -std=c++20 -O2 -I "$ROOT/js/include" -I "$ROOT/core/include" -I "$ROOT/third_party/quickjs" \
    "${COMMON_SRCS[@]}" "$ROOT/build/js_ultra/libjs_ultra.a" "$ROOT/build/quickjs/libquickjs.a" \
    "$ROOT/build/ucl/libucl.a" "$ROOT/build/ultra_core/libultra_core.a" \
    "$ROOT/build/quickjs/libquickjs.a" -ldl -lpthread -lm -o "$OUT_DIR/bench_engines"
  V8_LINKED=0
fi

if [[ "$MODE" == "quickjs" || "$MODE" == "both" ]]; then
  echo "[bench] --- quickjs ---"
  "$OUT_DIR/bench_engines" quickjs
fi
if [[ "$MODE" == "v8" || "$MODE" == "both" ]]; then
  if [[ "$V8_LINKED" == "1" ]]; then
    export ULTRA_ICU_DATA_DIR="$V8_ROOT/out/Release"
    echo "[bench] --- v8 (ULTRA_ICU_DATA_DIR=$ULTRA_ICU_DATA_DIR) ---"
    "$OUT_DIR/bench_engines" v8
  else
    echo "[bench] v8: skipped — monolith/core not available"
  fi
fi
