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
