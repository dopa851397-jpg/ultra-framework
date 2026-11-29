#!/usr/bin/env bash
# Ultra V8 Engine — بناء النواة (libultra_v8core.a) بسلسلة clang المُحكَمة حصريًا.
# لا يستخدم أي مترجم نظام؛ يتطلب شجرة V8 مبنية كلبنة تحضيرية (tools/engine/engine_build.py).
# الأعلام تُشتق آليًا من ملف ninja الخاص بـ v8_base_without_compiler — لا تُصان يدويًا:
#   التعريفات V8_* و_LIBCPP_* وUSE_* وكل ما يؤثر في ABI الرؤوس (V8_ENABLE_STATIC_ROOTS،
#   V8_EXTERNAL_CODE_SPACE، V8_31BIT_SMIS_ON_64BIT_ARCH، V8_EMBEDDER_DATA_ARRAY_SIZE، …)
#   ومسارات gen/ و include/ اللازمة للرؤوس المولّدة.
# الاستخدام: tools/engine/build_v8core.sh [v8_root]
set -euo pipefail

V8_ROOT="${1:-${V8_ROOT:-/home/user/ultra-prep/v8}}"
LLVM_BIN="$V8_ROOT/third_party/llvm-build/Release+Asserts/bin"
CLANGXX="$LLVM_BIN/clang++"
AR="$LLVM_BIN/llvm-ar"
[ -x "$AR" ] || AR="$(command -v ar)"
[ -x "$CLANGXX" ] || { echo "error: hermetic clang++ not found at $CLANGXX" >&2; exit 2; }
[ -f "$V8_ROOT/out/Release/obj/libv8_monolith.a" ] || { echo "error: v8_monolith.a missing — run the V8 build first (see docs/ENGINE-MANIFEST.md)" >&2; exit 2; }
[ -f "$V8_ROOT/out/Release/icudtl.dat" ] || { echo "error: icudtl.dat missing in $V8_ROOT/out/Release" >&2; exit 2; }
NINJA_FILE="$V8_ROOT/out/Release/obj/v8_base_without_compiler.ninja"
[ -f "$NINJA_FILE" ] || { echo "error: $NINJA_FILE missing — cannot derive ABI flags" >&2; exit 2; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SRC="$ROOT/v8_ultra/core/ultra_v8_core.cpp"
INC="$ROOT/v8_ultra/core/include"
OUT_DIR="$ROOT/v8_ultra/core/build"
mkdir -p "$OUT_DIR"

# اشتُقت من ninja نفسه: التعريفات + المسارات (نسبية إلى out/Release)
mapfile -t DERIVED < <(python3 - "$NINJA_FILE" "$V8_ROOT/out/Release" <<'PY'
import sys, shlex, os
txt = open(sys.argv[1]).read()
base = sys.argv[2]
def field(name):
    key = name + ' = '
    i = txt.find(key)
    assert i >= 0, name
    j = txt.find('\n', i)
    return txt[i:j].split('=',1)[1].strip()

defs = shlex.split(field('defines'))
defs = [t for t in defs if t.startswith('-D')]
incs = shlex.split(field('include_dirs'))
for t in incs:
    assert t.startswith('-I')
    p = t[2:]
    if not os.path.isabs(p):
        p = os.path.normpath(os.path.join(base, p))
    defs.append('-I' + p)
# تضمين شجرة V8 الجذرية و gen/include صراحة
defs.append('-I' + base.replace('/out/Release', ''))          # جذر v8
defs.append('-I' + os.path.join(base, 'gen', 'include'))
print('\n'.join(defs))
PY
)

"$CLANGXX" -std=c++20 -O2 -g0 -fno-omit-frame-pointer \
  -fno-exceptions -fno-rtti \
  -fvisibility=hidden \
  -nostdinc++ \
  -isystem "$V8_ROOT/third_party/libc++/src/include" \
  -isystem "$V8_ROOT/third_party/libc++abi/src/include" \
  -I "$V8_ROOT/buildtools/third_party/libc++" \
  "${DERIVED[@]}" \
  -I "$INC" \
  -Wall -Wextra -Wno-unused-parameter \
  -c "$SRC" -o "$OUT_DIR/ultra_v8_core.o"
"$AR" rcs "$OUT_DIR/libultra_v8core.a" "$OUT_DIR/ultra_v8_core.o"
echo "built: $OUT_DIR/libultra_v8core.a (flags derived from $NINJA_FILE)"
echo "note: استهلاك هذه المكتبة يتطلب الربط مع libv8_monolith.a و libicui18n.a/libicuuc.a و libc++.a/libc++abi.a من $V8_ROOT/out/Release/obj/ و ldflags كما في v8_ultra/tests/ultra.ub.json"
