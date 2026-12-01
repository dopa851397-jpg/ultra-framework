# Test evidence policy

- Runtime suites exercise real QuickJS, sockets/OpenSSL, native windows/Xvfb and Vulkan/lavapipe. Test fixtures are not replacement implementations.
- Record suite **and sub-suite** skips. UPAL returning zero while Wayland prints SKIP does not verify Wayland.
- Exit codes, commands, commit/environment, raw small logs and machine-readable reports live in `evidence/<date>/`.
- Python build/compiler tests use `unittest` (stdlib), actual GCC/ELF execution and temporary projects; no external test framework required.
- WPT/framework/sanitizer/platform matrices remain separate gates until they have real harnesses and results. package.json framework detection is not a framework test.
- Never label `0 checks run` as a passed feature. A failure to provision a fixture is infrastructure/skip, not correctness success.
- Tests should have deadlines and avoid changing user files; scratch output goes under build/ or temporary directories. Loopback test certificates must not enter Git.

## Baseline, before this work branch changes

`evidence/2026-12-01/baseline-runtime.json` + `baseline-graphics.json`: 8 suites exit0; Wayland not run. net=58, webrt=95, X11=20, Vulkan=14 checks. `baseline-hello-report.json`: actual ICU78.2/QuickJS/native raster path.

`baseline-ubuild-defects.json` records failing behavior, including successful exit codes that are bugs. These are not positive test results. Regression coverage must prove their opposite after repair.

The remote CI snapshot only applies to commit 447fab7e. New local commits have **NOT RUN** GitHub Actions until pushed and their exact run observed.

## Current local result (2026-12-01 work branch)

| Command / scope | Result |
|---|---|
| `python3 -m unittest discover -s tests/ubuild -v` | 31 PASS (real GCC/ar/ELF, regression gates) |
| `python3 -m unittest discover -s tests/compiler -v` | 22 PASS, including native build/run/full pixel oracle and relocated package |
| `python3 -m unittest discover -s tests/sdk -v` | 18 PASS; real fixture libraries and disposable archive/path security tests |
| UBuild eight runtime suites (see build/REPRODUCING.md) | 7 PASS, 1 PARTIAL (UPAL: Wayland skipped), 0 FAIL |
| Fresh actual SDK + `tests/sdk/sdk_flow_test.sh` | 32 PASS, 0 FAIL; seven are framework *name detection*, not framework compatibility |
| hello_ultra / actual ICU78.2 + QuickJS | PASS after the new executor (ICU457 TUs rebuilt) |
| `uboot.py --jobs 2 --fail-on-skip test upal_tests` | exit1 expected: no Wayland compositor, X11 still exercised |
| `tools/audit-glibc-symbols.sh build/core_tests/core_tests 2.31 3.4.28 1.3.12` | exit1 expected: host GLIBC2.38/GLIBCXX3.4.31 exceed ceilings |

No total assertion count is invented for C++ suites that do not publish one. Python tests total 71 named cases; the 32 SDK flow checks are separate. Unit/E2E logs were captured while some suites ran concurrently, so their wall times are not performance comparisons. Controlled measurement is separate.

The original 19 build regressions produced 12 failures/3 errors, redirect tests 5 failures, first native E2E 1 I/O failure, and six original registry tests 5 failures before fixes. These red logs remain under evidence alongside final results. Full reports: PHASE-E1-BUILD-GATES, PHASE-E3-NATIVE-COMPILER, PHASE-E4-SDK.

CI definitions now include these tool suites, but no new GitHub CI was executed. Full SDK flow requires a real ICU checkout and is not replaced by the small cache fixture tests. Python3.8 **grammar** checked for new Python files; Python3.8/Ubuntu20.04 runtime not executed locally.

All 71 Python tests, eight runtime suites, native example and a fresh full SDK flow were rerun at clean functional commit `a1408eef1dbd16ac8b3c9b1a0c95f7c6bed04167`. `validation-commit.json` and `validated-*.log/json` capture that final pass. Later changes in the delivery commit are documentation/evidence only. Raw terminal logs may have trailing whitespace removed in their committed text copies; no result lines are discarded.
