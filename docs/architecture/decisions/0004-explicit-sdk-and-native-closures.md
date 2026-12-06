# ADR 0004 — Explicit SDK and native-profile runtime closures

- Date: 2026-12-01
- Status: Accepted and locally tested

## Context

Repository discovery lists optional engine adapters as static libraries even when their engine artifacts are unavailable. The old application SDK packer compiled every such library while its manifest declared V8 excluded. A permissive shared linker can leave unresolved bridge symbols and create a success-shaped SDK. Conversely, deleting components from arbitrary JS applications based on name/regex scans is unsafe.

## Decision

1. Application SDK roots are an explicit compatibility flavor: gfx, WebRuntime, UPAL, Vulkan and native ICU; the dependency graph computes the required core/UCL/QuickJS/network closure. It is a conservative superset, not adaptive pruning.
2. Engine SDK/upstream V8/Blink toolchains remain separate, pinned and unchanged. The optional V8 adapter is **not deleted**; applications requiring it need its proven engine closure.
3. Shared native SDK link must reject unresolved symbols. Ship source-derived module names and the actual license texts with hashed payload files.
4. Native-static-v0 compilation has a **different proven closure**: core/UCL/software gfx only, selected from its explicit language semantics. No dynamic JS is accepted, so excluding JS/network/ICU is justified for this profile only. UCL host feature probes are not equated with renderer use.
5. SDK hashes/path validation provide integrity, not publisher authentication. Package signing and ABI certification remain separate release gates.

## Evidence / consequences

18 SDK/cache/registry regression tests and a 494-object full SDK pack followed by 32 passing flow checks. Native E2E tests assert the three-library closure, actual output and relocated execution. Remaining duplication in compilation/packaging will be consolidated through tested interfaces, not a wholesale rewrite. No generic app pruning, browser support, release license or platform support is implied.
