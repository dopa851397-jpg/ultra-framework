# Changelog

## Unreleased — engineering round 2026-12-01

### Evidence and decisions
- Verified ultra-framework@447fab7e and renderer@28d1a809 against the complete master reference.
- Reproduced existing native/runtime/graphics/network/ICU tests and documented their actual scope and skips.
- Recorded UBuild freshness defects, false-positive MSV gates, missing language/UltraCC/web engine, SDK and dependency audit gaps.
- Added prioritized roadmap and current architecture decisions, explicitly superseding the historical WKWebView product mandate.

### Build / security corrections
- Added per-TU SHA-256 actions, actual compiler/linker inputs, unique objects, output recovery, fresh deterministic archives and atomic locked publication; UltraPack consumes the exact current object list.
- Added truthful test skip/partial/timeout statuses and final-ELF MSV gates; CI definitions updated, not remotely run.
- Prevented credential forwarding across redirect origins; reject redirect userinfo/non-HTTP(S).
- Fixed framebuffer buffered-write/close error reporting (real /dev/full regression).
- Hardened SDK registry IDs, manifest paths, empty verification, bounded archive extraction and receipt-only reinstall; hashes still do not authenticate publishers.

### Native compiler / SDK
- Added explicit native-static-v0 parser, spans, typed constants, semantic IR, checked folding, scene lowering, safe C++ bootstrap emission and native build/package command.
- Added exact native pixel/output/relocation/negative tests; limited ASCII flow is not HTML5, DOM/CSS, web-framework support or UltraCC.
- Fixed legacy SDK CLI cache header/tool/SDK-content keys and same-size corruption; preserve last good binary on failed compile/link.
- Defined application SDK module closure excluding optional V8, fail-closed shared linking, actual license payloads and fresh static/shared install/build/run flow.
- Added a reproducible UBuild measurement driver over copies of real core/UCL/GFX sources, with repeated clean/change/cache/relink/package scenarios and raw output hashes.

### Validation
- 31 build/gate + 22 compiler + 18 SDK/registry tests PASS. Runtime: 7 PASS / 1 PARTIAL (Wayland absent), no failures. Full SDK flow: 32 PASS / 0 FAIL. ICU457-source hello rebuilt and run successfully.
- Host ELF correctly fails the older Linux MSV; strict UPAL gate fails on missing Wayland. No hidden coverage/OS-support claim.
- See docs/testing, docs/benchmarks and the round report for commands, failures before repair, environment and limits.

No release, push, main merge or new remote CI is implied by this local changelog.
