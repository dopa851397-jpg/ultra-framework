# E4 — SDK closure, cache correctness and a fresh real SDK flow

Date: 2026-12-01. Result commit: the commit adding this document (`git log --diff-filter=A -- docs/testing/PHASE-E4-SDK.md`). Host: Debian13/Linux x86_64, GCC14.2; no cross-platform/MSV assertion.

## Implemented changes

- `pack_sdk.py` now selects explicit roots (gfx, WebRuntime, UPAL, Vulkan, native ICU) and their 10-module dependency closure, **not every discovered static library**. Optional `v8_ultra` remains in the repository but is not accidentally compiled/shipped in the QuickJS application SDK. No upstream dependency is deleted.
- Shared SDK link uses `-Wl,-z,defs` to reject unresolved native symbols; positive test loads/calls a real shared function, negative test shows the old permissive command accepts an undefined engine-like symbol and the new command rejects it.
- The packer respects CC/CXX/AR/jobs, uses deterministic archives, includes actual QuickJS MIT and ICU Unicode license texts, records closure and actual host compiler. Gzip headers are normalized; full SDK determinism across different hosts is **not** claimed. `SOURCE_DATE_EPOCH` can fix manifest time.
- Legacy SDK CLI cache keys now consume actual compiler dependencies, tool/environment/include-search identity and SDK manifest bytes. Output cache objects are SHA-256 verified, not only size-checked. Cache writers/eviction are locked; failed compile/link preserves the last good artifact. Linking always consumes current SDK library contents.
- `sdk_actions.py` reuses UBuild input/tool primitives. SDK source compilation still has its separate full-rebuild loop; it is not a UBuild daemon or shared remote CAS.
- Registry/file-map path and integrity checks reject empty verification, escaping manifest paths, unsafe IDs, duplicate/link/special archive entries and oversized archives. Reinstall verifies existing bytes rather than trusting a receipt. See the separate security report for boundaries.

## Tests

```sh
python3 -m unittest discover -s tests/sdk -v
```

**18/18 PASS** (9 cache/closure/link cases, 9 registry safety cases). Cache tests use a small **real GCC-built fixture library** to isolate correctness, not a mocked production runtime. Real runtime coverage follows.

```sh
export ULTRA_RENDERER_ROOT=/path/to/my-web-renderer-at-28d1a809
python3 tools/sdk/pack_sdk.py --jobs 2 --out-dir build/sdk-validation
python3 tools/registry/registry.py init build/sdk-registry
python3 tools/registry/registry.py add build/sdk-registry \
  build/sdk-validation/ultra-sdk-0.1.0-linux-x64.tar.gz
ULTRA_HOME="$PWD/build/fresh-sdk-home" ULTRA_REGISTRY="$PWD/build/sdk-registry" \
  bash tests/sdk/sdk_flow_test.sh
```

A fresh actual SDK compiled **494 C/C++ objects** (including ICU457), shared link passed, 33 payload files were staged. The full flow reported **32 PASS, 0 FAIL**: clean install/verify/create/static build/run; second app compiles only its two app TUs; JS edit yields one cache hit/one miss; cache cleaning preserves SDK; tar/deb packaging; relocated static package executes with empty PATH; corruption negative; offline reuse; actual shared-runtime build/run. Seven framework tests in that flow are **name detection only**, not React/Vue/etc application compatibility. `.deb` was built, not installed on another OS.

One pack observation: 158.30s wall; largest-child RSS 342232KiB; `.so` 9,287,392B; `.a` 14,216,004B; tar.gz 12,152,254B; staged payload 34,434,090B. SDK unit tests overlapped the first ~12 seconds: this is a packaging observation, **not a controlled performance comparison**. Raw log includes the exact artifact SHA.

Evidence: `sdk-pack.log`, `sdk-flow-safe.log`, `final-sdk-tool-tests.log`, `registry-safety-before.log` under `evidence/2026-12-01/`.

## Limits

SDKs built here require this host's ABI and system OpenSSL/X11/Wayland/Vulkan dependencies. No ABI/MSV release certification. Full SDK profiles still use the conservative superset; only the explicit native-static compiler profile selects a smaller runtime closure. Legacy CLI shared app packages do not yet bundle a relocatable SDK shared library. Registry remains unsigned, not a dependency solver/lockfile or trusted publisher channel. No vulnerability clearance or complete transitive/artifact SBOM. Engine SDK verifier/build pipeline was not run locally. Ultra license remains an owner decision; no release/push/remote CI took place.

## Clean-commit follow-up

On `a1408eef1dbd16ac8b3c9b1a0c95f7c6bed04167`, two new full SDK builds with fixed epoch produced identical 12,153,384-byte tar archives, SHA256 `ef3bbed06e3d3ed3601031f90172e0c3f74563c489fbcb19fafb2956738a8f8f`; wall157.32/157.56s. These contain the corrected current notices, so their size/hash differs from the earlier observational package above. A new local registry and fresh home then repeated the **32/0** full flow using this exact package. See benchmarks/MEASUREMENTS-2026-12-01.md, sdk-repro.json and validated-sdk-flow.log. Same-host reproducibility is established for this pinned input set; cross-host remains untested.
