# `native-static-v0` — executable, deliberately bounded compiler profile

**Status: IMPLEMENTED for the exact subset below; Linux x86_64 build/run tested.**
This is the first versioned Ultra compiler/runtime seam, not the final language, an HTML5 parser, a CSS engine, DOM, web-framework support or UltraCC. Existing SDK JavaScript applications keep their own `ultra build` path.

## Run the complete pipeline

From the repository root, with Python 3 and GCC/binutils on the development host:

```sh
./ultra compile apps/native-static/hello.ultra.html \
  --profile native-static-v0 --name hello_native --out build/native-hello \
  --package build/hello-native.tar.gz
./build/native-hello/hello_native \
  --frame build/native-hello/frame.ppm --report build/native-hello/run.json --text
```

Expected text (glyph appearance is uppercase, see below):

```text
Ultra Native
Answer: 42
Ready: true
No JavaScript engine in this profile.
```

`--check` runs parsing, typing, folding and scene validation without generating a binary. `--emit-only` writes source/IR/C++ without invoking GCC. `--diagnostics FILE.json` writes machine-readable errors. `--width/--height` set the explicit viewport; default 640×360, each dimension in [64,2048]. `--build-root` selects the UBuild output tree; the default shares existing runtime objects in `build/`. `--package` requires a full build. Failed recompilation returns nonzero and marks its report failed; previous good binaries are retained, not represented as new output.

## Input structure

Optional leading `<!doctype html>`, exactly one explicit `html`, optional `head`, then exactly one `body`. Closing tags are required except `meta`/`br`. Normal `<!-- comments -->` are ignored. HTML entity references must end with `;`. Bogus declarations, unknown tags/attributes, duplicate attributes and implicit/optional closing tags are errors.

| Element | Attributes / placement |
|---|---|
| `html` | optional `lang` metadata; root only |
| `head` | no attributes; before body |
| `title` | one title, plain metadata; not rendered |
| `meta` | only `charset="utf-8"` |
| `script` | only `type="application/ultra"`, inside head; typed constants, **not JavaScript** |
| `body` | optional `id`, inline `style` |
| `div`, `p`, `h1`, `span` | optional unique nonempty `id`, inline `style`; strict nesting in frontend table |
| `br` | no attributes; line break |

Unsupported examples such as `<button>`, `<style>`, `onclick`, `class`, `<img>`, JavaScript, network resources, CSS selectors/flex/grid and Unicode shaping are rejected, not approximated silently. Native IDs are validated but are not a DOM API.

## Typed constants and expressions

```html
<script type="application/ultra">
  // Earlier constants are visible; no forward references or reassignment.
  const answer: i32 = 6 * 7;
  const ready: bool = answer == 42;
  const name: string = "Ultra" + " Native";
</script>
```

- Scalar types: `i32`, `bool`, `string`. No implicit conversions, variables, loops, functions, imports, dynamic state or compile-time arbitrary execution.
- Decimal i32 literals; `-2147483648` and `2147483647` are valid. Every arithmetic intermediate is checked. Overflow/division by zero is a source diagnostic, not Python arbitrary-width semantics or C++ UB.
- Arithmetic `+ - * / %`, unary `+ -`, comparisons `< <= > >=`, equality `== !=`, booleans `! && ||`, parentheses. Precedence is conventional. Division truncates toward zero; remainder follows the dividend. Booleans short-circuit evaluation, but both sides are type checked.
- JSON-style double-quoted strings, string concatenation/equality. NUL/surrogates are rejected. Strings are limited to 4096 characters, declarations to 256.
- Text bindings: `{{ answer }}`, `{{ ready }}`. Scalars format as decimal, `true`/`false` or string. Use `&lt;` for a `<` operator inside markup text; source positions survive entity decoding.

## Scene contract, not browser layout

- Opaque `#rgb`/`#rrggbb` colors only. `color` inherits; `background-color` is accepted **only on body**. No other properties.
- Fixed 16-pixel padding; text uses scale 2, h1 scale 3, glyph advance `6*scale`, line advance `10*maximum-line-scale`, block gap 8 pixels. ASCII whitespace collapses, words wrap, oversized words split. Viewport overflow is diagnosed instead of clipped unnoticed.
- Reuses `gfx/src/font5x7.cpp`. Supported glyphs are letters/digits, space and `! ' ( ) * + , - . / : < = > ? % _`. Lowercase uses the existing uppercase shapes; the text transcript preserves original case. Other characters, including unsupported ASCII punctuation and Arabic, produce `E_GLYPH` when rendered. ICU works elsewhere in Ultra; it is **not** wired into this profile's text rendering.
- Rendering uses the real Application/event loop, UCL and software Framebuffer; the output is a P6 PPM. No window, JS engine, networking, ICU or browser is linked into this profile's module closure. UCL can probe optional host GPU libraries; its backend label does not mean this scene uses Dawn/WebGPU.

## Explicit passes and artifacts

1. `model.py` / `frontend.py`: bounded UTF-8 source, source spans and strict tree.
2. `expressions.py`: lexer + precedence parser, not regex substitution/eval.
3. `semantics.py`: names/types, markup/style validation → `ultra.semantic.v0`.
4. `optimizer.py`: checked constant folding → `ultra.constants.v0`, preserving the original typed IR separately.
5. `scene.py`: deterministic text/scene lowering → `ultra.scene.v0`.
6. `codegen.py`: numeric-byte C++ emitter → `gen/main.cpp`. Source text cannot become C++ syntax or a shell command.
7. `driver.py` / UBuild: generated module + **actual** GCC compilation/link → ELF. All compiler tools are developer-host dependencies, not app-runtime requirements.

`input.ultra.html`, `semantic.json`, `optimized.json`, `scene.json`, `native.ub.json`, `gen/main.cpp`, `compile-report.json` preserve the chain. IR carries source SHA-256 and version/profile. Source spans are zero-based Unicode code-point offsets, end-exclusive, with one-based line/column (not UTF-8 byte offsets). JSON output is canonical and independent of machine timestamps; names refer to the input basename.

The backend emits C++ and links existing libraries. There is no direct instruction selector/register allocator/object writer or UltraCC in this increment. Do not market the subset as HTML/CSS/Web compatibility or a Clang replacement.

## Packaging and security scope

Native tar packages include binary hash/source hash, runtime module closure, ELF `DT_NEEDED` system libraries, README and notices. GNU gzip/tar metadata is normalized; repeat package bytes are tested on the same host. A moved package runs with empty `PATH` and an absent renderer, without source/SDK/Python/Node/Bun. System C/C++ shared libraries and their ABI remain requirements; this host's binary is not MSV-certified.

Source limit 256KiB, tree nodes 4096, nesting/expression depth 64, expression tokens 8192, rendered text 65536 characters. Bounded seeded malformed-input/property tests are **not** a full fuzz/sanitizer/security audit. Native code and the preexisting runtime are not an OS sandbox. Ultra's license is still unselected; local packaging is not release authorization.

Tests: `python3 -m unittest discover -s tests/compiler -v` — 22 tests, including actual ELF execution, independently constructed exact pixel oracle, rebuild behavior, IO failures and package relocation. See `docs/testing/PHASE-E3-NATIVE-COMPILER.md`.
