# E3 — Native compiler/runtime vertical slice

Date: 2026-12-01. Baseline had no Ultra frontend/IR. The result commit is the commit introducing this document (`git log --diff-filter=A -- docs/testing/PHASE-E3-NATIVE-COMPILER.md`). Contract: [native-static-v0](../language/NATIVE-STATIC-V0.md), ADR0003.

## What was implemented

`compiler/ultra/{model,frontend,expressions,semantics,optimizer,scene,codegen,driver}.py` implements separated parsing/source spans/type checks/typed IR/checked folding/scene lowering/C++ emission. `ultra compile --profile native-static-v0` integrates this opt-in path without replacing the existing JS SDK build. `apps/native-static/hello.ultra.html` exercises typed arithmetic, booleans, strings and text bindings. GCC/UBuild compile a real executable using core/UCL/gfx only.

## Actual validation

```sh
python3 -m unittest discover -s tests/compiler -v
```

**22/22 PASS**: 15 unit/property/negative tests plus 7 native E2E tests. This includes 200 independently evaluated arithmetic expressions and 800 seeded malformed-input attempts, not 1000 additional named unit tests or a full fuzz campaign.

- Inspect semantic/optimized IR distinction and types, precedence, ranges, overflow, short-circuit semantics, exact source line/column and entity offsets.
- Reject malformed declarations/structure, unsupported JS/CSS/tags/attributes, unknown/forward/duplicate names, wrong types, excessive size/depth/strings, missing glyphs and viewport overflow.
- Compile/load actual ELF, run the actual Application/event loop, assert output `A2`, and compare the **whole PPM byte sequence** to an independently constructed 128×80 pixel oracle.
- Change constant to A3; exactly one generated TU recompiles; output and binary change. Immediate no-change rebuild compiles/links zero actions.
- Build and compare two full package byte sequences; extract to a different directory; execute with empty PATH and absent renderer; verify no QuickJS/network entry points in binary and no engine/interpreter DT_NEEDED.
- Reject runtime unknown options and unwritable frame/report destinations.

## Failure found and repaired, not hidden

The first full E2E run gave **22 tests, 1 failure**: the existing `Framebuffer::SavePpm` returned true after writing to `/dev/full`. The real app therefore falsely returned success. `gfx/src/framebuffer.cpp` now checks both `ferror` and `fclose`; `gfx_tests` has a direct regression, and native E2E asserts exit74. This is a bounded I/O correctness fix, not a graphics rewrite. Invalid HTML marked declarations were also made fail-closed instead of relying on the tokenizer's permissive bogus-comment handling.

Evidence: `evidence/2026-12-01/compiler-e2e-before.log`, `final-compiler-tests.log`, `final-runtime.json`. The latter still has UPAL PARTIAL because no Wayland compositor exists. No remote CI result for this work.

## Not implemented

General Ultra modules/functions/tasks/state/ownership, HTML5 tree construction, DOM/CSS/layout, events/reactivity, Unicode shaping, web frameworks, direct native backend, UltraCC, sandbox and other OS targets. The new small native closure is a proven profile, not a generic analyzer proving arbitrary JavaScript dependencies removable. Existing upstream engine tools are retained.
