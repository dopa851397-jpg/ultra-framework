# UBuild local action correctness (2026-12-01)

## Contract

`tools/uboot/uboot.py` retains module manifests/graph/CLI; `actions.py` implements per-translation-unit freshness. It uses real host GCC/GNU-compatible linker/binutils. It is **not** a replacement C++ compiler, a daemon, a sandbox, a remote cache or fully hermetic toolchain.

- Source patterns must each match at least one regular file; empty modules fail instead of producing success-shaped empty archives.
- Object names combine source basename and a 20-hex SHA-256 of the module-relative source path. Two `value.cpp` files cannot alias.
- GCC `-M` and `-MD` record actual inputs, including system headers. Content SHA-256, not mtime, decides freshness.
- Include search-directory inventories detect new/shadowing/optional headers. A conservative invalidation is acceptable; stale output is not.
- Command, selected toolchain environment digest, compiler executable/version/target and known GCC subordinate tools participate in keys. Environment values are not written into records.
- Objects and final artifacts are verified against output hashes. Deleting/corrupting an executable relinks; corrupt objects recompile.
- Each link records real `--trace` inputs, including startup objects, linker scripts and `-L`-resolved libraries. Changes to selected libraries invalidate the link.
- Compilation publishes objects/records atomically after comparing inputs before/after. A fresh `ar rcsD` archive contains only current objects. Last good artifacts survive compile/link failure; the command still returns nonzero.
- A POSIX output-tree lock serializes writers. Different output roots can be built independently; there is no cross-platform lock implementation claim.
- `build-report.json` records compiled/reused counts, link status, duration and artifact hashes. `.build.json` records the exact object list for UltraPack; old wildcard object discovery is no longer trusted.

## Migration / CLI

The first build after upgrading invalidates old `.stamp` caches. Old objects need not be deleted, but are never in the new link/object manifest. `CC`, `CXX`, `AR` select host tools (GCC-compatible flags required). `--manifest PATH` adds one generated manifest outside normal discovery, used by the native compiler pipeline. `${ROOT}` now expands consistently to the specified root.

```sh
python3 -m unittest discover -s tests/ubuild -v
python3 tools/uboot/uboot.py --jobs 2 build core_tests
python3 tools/uboot/uboot.py --jobs 2 build core_tests   # inspect compiled=0, linked=0
```

## Honest test status

`test` defaults to discovered **test modules and dependencies**, not unrelated apps requiring ICU. Empty/non-test selections fail. Each test runs in its own process group with a default 60-second deadline (`--test-timeout`). Timeout kills its process group. Reports distinguish PASS, PARTIAL (sub-suite SKIP messages), SKIP (exit77), FAIL and TIMEOUT. All-skipped returns77; `--fail-on-skip` rejects partial/skipped coverage. CI that allows partial coverage still must read the report.

## Remaining limits

- No action sandbox; builds consume host toolchain/environment and trusted manifests. Do not build untrusted projects as a privileged account.
- GCC-compatible POSIX backend only tested; arbitrary compiler wrappers, linker plugins, response files, unusual search flags and external files opened by tools are not a hermetic dependency model.
- Directory inventories and dependency scans add overhead. No performance win is claimed without separate repeated benchmarks.
- No content-addressed restore store/daemon/remote execution yet. Reused local objects are not a CAS implementation.
- Time macros, generated dependency scheduling and environment-dependent tools require explicit reproducibility discipline; same-host deterministic `ar` is not a guarantee for all app builds.
