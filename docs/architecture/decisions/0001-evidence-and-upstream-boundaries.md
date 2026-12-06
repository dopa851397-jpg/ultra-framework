# ADR 0001 — Evidence gates and isolated upstream builds

- Date: 2026-12-01
- Status: Accepted for implementation in this work branch
- Baseline: 447fab7e5d8a2ea6631cbb1bc0087a0de100d9d6

## Context
The reference distinguishes goals from source. The public renderer lacks the original build graph and several required generators. Current Ultra has working native libraries and QuickJS; V8 has successful remote CI, Blink has no embedder. UBuild has reproducible freshness defects. The owner rejects GN/Ninja/depot_tools/Clang as permanent developer dependencies, not proven upstream bootstrap necessities.

## Decision
1. Preserve the current runtime and engine interface. Repair build correctness before adding cache/daemon claims.
2. Keep pinned upstream build tools in the engine pipeline until a replacement actually builds the required targets. Do not claim Clang replacement.
3. Keep renderer@28d1a809 as ICU source/audit reference; use Chromium@44de5024 and its matching V8@3cf8db6c for the existing engine pipeline. No cross-revision linking.
4. Classify source existence, local build, local execution, remote CI and platform support separately. A skipped check is not a pass. A hardware capability flag is not a linked web implementation.
5. Architecture and acceptance criteria are versioned with code. Every round records commands, exit codes, environment, baseline and result commit.

## Consequences
No dependency deletion. Native language work can progress without the heavy web runner, but cannot satisfy web L2. UBuild/GCC/Python remain build-time bootstrap tools; native application execution must not need Python/Node/Bun. V8/Blink artifacts and full source checkouts are not committed to the application repository.
