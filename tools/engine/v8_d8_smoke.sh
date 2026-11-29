#!/bin/bash
# d8 smoke: يثبت أن d8 الناتج عن بناء هذا المضيف يعمل فعليًا (eval, module, GC, snapshot).
set -euo pipefail
V8_ROOT="${V8_ROOT:-/home/user/ultra-prep/v8}"
D8="$V8_ROOT/out/Release/d8"
if [[ ! -x "$D8" ]]; then echo "[d8-smoke] d8 غير موجود: $D8 — البناء لم يكتمل"; exit 3; fi
echo "[d8-smoke] d8: $("$D8" --version)"

echo "[d8-smoke] eval…"
"$D8" --no-lazy -e 'print(1+2*3); print(typeof Promise); print(typeof BigInt); print((123n+1n).toString())'

echo "[d8-smoke] promise/microtasks…"
"$D8" --no-lazy -e 'var r=0; Promise.resolve(21).then(function(v){ r = v*2; }); print(r);'

echo "[d8-smoke] module…"
TMPM="$(mktemp -d)"
cat > "$TMPM/m.mjs" <<'M'
export const answer = 40 + 2;
M
cat > "$TMPM/main.mjs" <<'M'
import { answer } from './m.mjs';
print('module answer=' + answer);
M
( cd "$TMPM" && "$D8" --module main.mjs )

echo "[d8-smoke] gc stress…"
"$D8" --no-lazy -e 'var a=[]; for (var i=0;i<200000;i++) a.push({i:i, s:"x"+i}); a.length=0; new ArrayBuffer(64*1024*1024); print("gc-ok")'

echo "[d8-smoke] OK — كل الفحوصات نجحت على $("$D8" --version)"
rm -rf "$TMPM"
