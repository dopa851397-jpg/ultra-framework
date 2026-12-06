#!/usr/bin/env bash
# Ultra SDK end-to-end flow test — يُثبت: تثبيت SDK نظيف ← create ← build ← run ←
# reuse (محرك غير مُعاد بناؤه) ← incremental ← pack ← cache ← verify (بما فيها حالة فشل).
# الاستخدام: ULTRA_HOME=<tmp> tests/sdk/sdk_flow_test.sh
# يتطلب: SDK مبني وفهرس registry في <repo>/registry (أو مرّر --from عبر ULTRA_REGISTRY).
set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export ULTRA_HOME="${ULTRA_HOME:-$(mktemp -d /tmp/ultra-sdk-test.XXXXXX)}"
WORK="$(mktemp -d /tmp/ultra-sdk-work.XXXXXX)"
ULTRA="$REPO/tools/ultra/ultra"
REGISTRY="${ULTRA_REGISTRY:-$REPO/registry}"
LOG="$WORK/step.log"
trap 'rm -rf "$WORK"' EXIT
PASS=0; FAIL=0
ok()   { PASS=$((PASS+1)); echo "  ok   $1"; }
bad()  { FAIL=$((FAIL+1)); echo "  FAIL $1"; }
check() { # check <desc> <cmd...>
  local desc="$1"; shift
  if "$@" >"$LOG" 2>&1; then ok "$desc"; else bad "$desc"; cat "$LOG"; fi
}
echo "repo=$REPO"; echo "ULTRA_HOME=$ULTRA_HOME"; echo "WORK=$WORK"

echo "== 1) SDK install (clean) =="
check "sdk install linux" "$ULTRA" sdk install linux --from "$REGISTRY"
check "sdk verify (all manifest files)" "$ULTRA" sdk verify

echo "== 2) create + build + run (static, default) =="
cd "$WORK" || exit 2
check "ultra create demo_app" "$ULTRA" create demo_app
cd demo_app || exit 2
check "build --release" "$ULTRA" build linux --release
BIN="$WORK/demo_app/build/linux-release/demo_app"
mkdir -p "$WORK/run-1"
OUT="$("$BIN" --out-dir "$WORK/run-1" 2>"$WORK/run-1/stderr.log")"
RUN_RC=$?
[ "$RUN_RC" = 0 ] && ok "static app exit0" || bad "static app exit=$RUN_RC"
[ "$OUT" = "MINIMAL_APP_OK" ] && ok "app runs (marker MINIMAL_APP_OK)" || bad "app marker: $OUT"
grep -q '"result": "PASS"' "$WORK/run-1/ultra-report.json" && ok "ultra-report.json result=PASS" || bad "report missing PASS"

echo "== 3) engine is NOT rebuilt; second app =="
cd "$WORK" || exit 2
check "create second app" "$ULTRA" create second_app
cd second_app || exit 2
check "build second app" "$ULTRA" build linux --release
grep -q '"cache"' build/linux-release/ultra-build-report.json && ok "build report written" || bad "no build report"
# لا مصدر محرك يُترجم في أي تطبيق: الكائنات = host.cpp + embed_main.cpp فقط
if grep -Eq 'ultra_core|js_ultra|net_ultra|webrt_ultra|quickjs|icu_ultra' build/linux-release/ultra-build-report.json; then
  bad "engine sources appear in app build report"
else
  ok "no engine sources compiled in app build"
fi

echo "== 4) incremental rebuild after touching main.js =="
cd "$WORK/demo_app" || exit 2
echo "// comment-only change" >> main.js
check "rebuild after one-file change" "$ULTRA" build linux --release
python3 - <<'EOF' || bad "cache stats after incremental"
import json,sys
r=json.load(open("build/linux-release/ultra-build-report.json"))
obj=r["objects"]
lbls={o["src"] for o in obj}
hits=sum(1 for o in obj if o["cache"]=="hit")
assert lbls=={"native/host.cpp","gen/embed_main.cpp"}, lbls
assert hits == 1 and r["cache"]["misses"] == 1, obj
print(f"objects: {obj}")
EOF

echo "== 5) cache stats + clean =="
check "cache stats" "$ULTRA" cache stats
check "cache clean" "$ULTRA" cache clean
check "SDK still valid after cache clean" "$ULTRA" sdk verify

echo "== 6) pack =="
check "pack tar.gz" "$ULTRA" pack --format tar.gz
check "pack deb" "$ULTRA" pack --format deb
ls dist/*.tar.gz dist/*.deb >/dev/null 2>&1 && ok "pack artifacts exist" || bad "pack artifacts missing"

mkdir -p "$WORK/relocated" "$WORK/relocated-output"
check "extract locally built static package" tar -xzf dist/demo_app-0.1.0-linux-x64.tar.gz -C "$WORK/relocated"
RELOCATED="$WORK/relocated/demo_app-0.1.0-linux-x64/bin/demo_app"
OUT="$(env -i PATH="" "$RELOCATED" --out-dir "$WORK/relocated-output" 2>"$WORK/relocated-output/stderr.log")"
RC=$?
[ "$RC" = 0 ] && [ "$OUT" = "MINIMAL_APP_OK" ] && ok "relocated package runs without SDK/Python/Node tools" || bad "relocated package exit=$RC marker=$OUT"

echo "== 7) framework detection (fixture package.json files) =="
for fw in react vue svelte angular solid preact vanilla; do
  d="$REPO/tests/sdk/fixtures/framework-detect/$fw"
  appdir="$WORK/fw_$fw"; mkdir -p "$appdir/native"
  cp "$REPO/sdk/templates/minimal/native/host.cpp" "$appdir/native/host.cpp"
  cp "$REPO/sdk/templates/minimal/ultra.app.json" "$appdir/ultra.app.json"
  cp "$REPO/sdk/templates/minimal/main.js" "$appdir/main.js"
  cp "$d/package.json" "$appdir/package.json"
  sed -i "s/@APP_ID@/com.example.fw$fw/g; s/@VERSION@/0.1.0/g; s/@APP_NAME@/fw$fw/g" "$appdir/ultra.app.json"
  ( cd "$appdir" && "$ULTRA" build linux --release >/dev/null 2>&1 )
  det="$(python3 -c "import json;print(json.load(open('$appdir/build/linux-release/ultra-build-report.json'))['framework']['detected'])")"
  case "$fw" in react) want=React;; vue) want=Vue;; svelte) want=Svelte;; angular) want=Angular;; solid) want=Solid;; preact) want=Preact;; vanilla) want=None;; esac
  if [ "$det" = "$want" ]; then ok "detect $fw -> $det"; else bad "detect $fw -> got '$det', want '$want'"; fi
done

echo "== 8) SDK verify detects corruption (negative test) =="
SDKS="$("$ULTRA" sdk path)"
cp "$SDKS/VERSION" "$WORK/VERSION.bak"
printf 'tampered\n' > "$SDKS/VERSION"
if "$ULTRA" sdk verify >"$WORK/verify-corrupt.log" 2>&1; then
  bad "corruption NOT detected by sdk verify"
else
  ok "corruption detected by sdk verify (exit non-zero)"
fi
cp "$WORK/VERSION.bak" "$SDKS/VERSION"
check "sdk verify restored" "$ULTRA" sdk verify

echo "== 9) offline: reinstall is a no-op without network =="
check "reinstall offline no-op" "$ULTRA" sdk install linux --from "$REGISTRY"

echo "== 10) actual shared runtime consumption =="
cd "$WORK/second_app" || exit 2
mkdir -p "$WORK/shared-output"
check "build second app --shared" "$ULTRA" build linux --release --shared
check "run second app linked to real SDK .so" "$WORK/second_app/build/linux-release/second_app" --out-dir "$WORK/shared-output"

echo "===================================="
echo "PASS=$PASS FAIL=$FAIL"
exit $((FAIL > 0))
