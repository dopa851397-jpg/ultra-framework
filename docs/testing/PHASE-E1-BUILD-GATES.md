# E1 — Build correctness and truthful gates

Date: 2026-12-01. Baseline: 447fab7e; audit commit: 0e33288. Result commit is the commit introducing this document (`git log --diff-filter=A -- docs/testing/PHASE-E1-BUILD-GATES.md`).

## Changes
- `tools/uboot/actions.py`: actual per-TU inputs, tools/header/output hashing, unique objects, atomic publish, deterministic fresh archives, real linker input tracking, output lock.
- `tools/uboot/uboot.py`: keep graph/manifests, use action executor, validate sources/names/jobs, generated manifests, scoped test selection, deadlines and explicit partial/skip reporting.
- `tools/ultrapack/ultrapack.py`: consume validated object list, not stale wildcard files.
- `tools/audit-glibc-symbols.sh`: fail on missing files/non-ELF/archives and objdump errors.
- `.github/workflows/github-actions-ucl.yml`: add real build regressions and net_tests; audit final linked probes with explicitly selected GCC10 in MSV job, not `.a` files.
- `.gitignore`: preserve required docs/build, ignore Python generated caches.

## Tests

1. `python3 -m unittest discover -s tests/ubuild -v`: **31/31 PASS** after repairs. The first 19 regressions against old UBuild gave 12 failures and 3 errors (missing action records), before implementation; recorded, not hidden.
2. `python3 tools/uboot/uboot.py --jobs 2 test core_tests gfx_tests js_tests ucl_tests net_tests webrt_tests upal_tests gfxvulkan_tests`: **7 PASS, 1 PARTIAL (UPAL: X11 verified, Wayland skipped), 0 FAIL**.
3. `bash -n tools/audit-glibc-symbols.sh` and Python syntax checks: PASS.
4. No new GitHub CI run; local workflow edits are not proof that the Ubuntu20.04 provisioning failure has been fixed.

Evidence: testing/evidence/2026-12-01/{ubuild-regressions-before.log,ubuild-final.log,after-build-gates-runtime.json,after-build-gates-runtime.log}.

## Measurement / limits

New full rebuild+8-suite run: 71.74s, child max RSS 339060KiB. This is **not comparable** to the earlier 6-suite 64.589s run, so no speedup claim. The schema migration forced recompilation. No daemon/CAS/hermetic/cross-platform claims. Final ELF linked on this host still exceeds the old MSV; failure is correct. Host runtime/sub-suites and license limits remain as documented in status.

Next: credential redirect boundary tests/fix, then explicit native compiler slice; retain upstream tools and mature runtime libraries.
