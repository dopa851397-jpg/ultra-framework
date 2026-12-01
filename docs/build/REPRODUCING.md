# Reproduce the inspected native baseline

Scope: Linux x86_64, GCC bootstrap. No Node/Bun, GN/Ninja/Clang required for these commands. Upstream V8/Blink use their **separate** pinned build pipeline; do not remove it.

```sh
# Debian-family build/test dependencies (development host only)
sudo apt-get install g++ gcc binutils python3 pkg-config libssl-dev \
  libx11-dev libwayland-dev libxkbcommon-dev libvulkan-dev \
  mesa-vulkan-drivers xvfb xauth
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
