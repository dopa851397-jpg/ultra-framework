# Reproduce the inspected baseline and the implemented foundation

Scope: Linux x86_64, GCC bootstrap. No Node/Bun, GN/Ninja/Clang required for these commands. Upstream V8/Blink use their **separate** pinned build pipeline; do not remove it.

```sh
# Debian-family build/test dependencies (development host only)
sudo apt-get install g++ gcc binutils python3 pkg-config libssl-dev \
  libx11-dev libwayland-dev libxkbcommon-dev libvulkan-dev \
  mesa-vulkan-drivers xvfb xauth time
python3 tools/uboot/uboot.py verify-env
python3 tools/uboot/uboot.py --jobs 2 test \
  core_tests gfx_tests js_tests ucl_tests net_tests webrt_tests upal_tests gfxvulkan_tests
```

Do not use an unqualified `build` as proof all optional engines work. ICU needs an external checkout; v8_js_tests needs actual pinned V8 and the C bridge archives. The presence of v8_ultra source is not a linked engine.

## ICU end-to-end

```sh
git clone --depth 1 --filter=blob:none --no-checkout \
  https://github.com/dopa851397-jpg/my-web-renderer.git /path/to/renderer
# Checkout must resolve to the audited commit; a later branch tip is a different baseline.
git -C /path/to/renderer checkout 28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48
export ULTRA_RENDERER_ROOT=/path/to/renderer
python3 tools/uboot/uboot.py --jobs 2 build hello_ultra
mkdir -p build/hello-run
./build/hello_ultra/hello_ultra --out-dir build/hello-run --renderer "$ULTRA_RENDERER_ROOT"
```

For a space-limited audit, sparse-checkout ICU common/i18n/stubdata, `icu/common/icudtl.dat` and license; this was the method used in this round. Full renderer building is **not** implied. Commit and input hashes are in `docs/testing/evidence/2026-12-01/environment.json`.

## Toolchain policy

Current application tooling is Python stdlib + host GCC/binutils. This is not yet a self-hosted Ultra toolchain. Build outputs may depend on host glibc/libstdc++; audit **linked ELF** files, not static archives, before claiming any minimum OS. Reproducible builds must name compiler/sysroot/input versions and actual command lines. No cross-platform claim from Linux flags or #ifdef alone.

## Foundation regression suites + native language command

```sh
python3 -m unittest discover -s tests/ubuild -v
python3 -m unittest discover -s tests/compiler -v
python3 -m unittest discover -s tests/sdk -v
./ultra compile apps/native-static/hello.ultra.html --profile native-static-v0 \
  --name hello_native --out build/native-hello --package build/hello-native.tar.gz
./build/native-hello/hello_native --frame build/native-hello/frame.ppm \
  --report build/native-hello/run.json --text
```

The CLI retains `create/build/dev/pack` for the existing JS SDK applications. New `compile` is opt-in and rejects unsupported web features; see ../language/NATIVE-STATIC-V0.md. Old cache schemas invalidate once. UBuild's freshness contract and limitations are in INCREMENTAL-ACTIONS.md.

## Fresh full SDK (not the unit-test fixture SDK)

```sh
python3 tools/sdk/pack_sdk.py --renderer "$ULTRA_RENDERER_ROOT" --jobs 2 --out-dir build/sdk-validation
python3 tools/registry/registry.py init build/sdk-registry
python3 tools/registry/registry.py add build/sdk-registry \
  build/sdk-validation/ultra-sdk-0.1.0-linux-x64.tar.gz
ULTRA_HOME="$PWD/build/fresh-sdk-home" ULTRA_REGISTRY="$PWD/build/sdk-registry" \
  bash tests/sdk/sdk_flow_test.sh
```

Use a fresh home, not a previous same-version SDK with different bytes; replacement now requires an explicit uninstall. The checked-in historical registry index does not contain its blob, so do not use it as evidence installation from a clean checkout works. No credentials needed for a locally built registry. Do not treat unsigned external registries as authenticated sources.

## Repeatable measurement

```sh
python3 tools/benchmarks/ubuild_matrix.py --repeats 3 --output build/ubuild-benchmark.json
```

This copies real core/UCL/GFX sources to a temporary project, runs jobs=1/2 with three repetitions, validates executables, and removes only its temporary tree. It never edits working sources. No kernel cache flush or cross-host claim; inspect the source commit and dirty flag in JSON. GCC remains a temporary developer-side backend. `SOURCE_DATE_EPOCH=0` is set for this controlled fixture, not a claim every existing packaging path is reproducible.
