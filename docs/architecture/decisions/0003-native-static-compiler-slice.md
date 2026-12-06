# ADR 0003 — Explicit, fail-closed native-static compiler profile

- Date: 2026-12-01
- Status: Accepted for a bounded first compiler increment, not final language syntax

## Context
No Ultra HTML frontend/IR/UltraCC source exists in the available repositories. Implementing a toy browser and calling it compatibility would violate the vision. We can establish a real compiler pipeline over a documented subset without changing existing web projects or replacing mature runtime libraries.

## Decision
- Add an opt-in `native-static-v0` profile: HTML-shaped document structure, a strict set of text elements, typed constant declarations in `script type="application/ultra"`, source-position diagnostics, typed scalar expressions and text bindings.
- Keep parsing, semantic/type analysis, target-neutral semantic IR, constant folding and scene lowering as explicit passes. Reject unsupported markup/styles/scripts/events rather than silently approximating them or executing JavaScript at compile time.
- Lower the proven subset to C++ and build an actual native executable with existing UBuild/core/gfx. GCC is explicitly the temporary machine-code backend. This is not UltraCC and not a C/C++ compiler replacement.
- Reuse existing software framebuffer for deterministic pixel evidence. Font/shaping/layout limits are part of the profile contract; no HTML5/CSS/DOM/framework support claim.
- Emit canonical, versioned IR and source hashes; package only the runtime closure actually used. Preserve the original input and source locations for diagnostics. No network/package resolution during compilation.

## Acceptance
Positive and negative syntax/type tests, deterministic IR, optimizer equivalence tests, bounded malformed-input tests, native compile/run with exact text/pixel assertions, failure on unsupported JS/CSS, rebuild after input change, relocatable package execution without Python/Node/Bun. Tests must exercise actual generated code and runtime, not mocks.

## Consequences / next step
Types/components/state/tasks/modules and a direct native backend remain PARTIAL/MISSING until separately specified, implemented and tested. The profile may evolve by version; existing HTML remains on the independent future web-compatibility path. This increment proves a compiler/runtime seam, not a successful web engine.
