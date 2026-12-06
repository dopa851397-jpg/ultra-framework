"""Unit/negative/bounded property tests of actual compiler passes (no mock frontend)."""
import random
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from compiler.ultra import canonical_json, compile_source, Diagnostic
from compiler.ultra.codegen import emit_cpp
from compiler.ultra.model import MAX_SOURCE_BYTES


def document(body="<p>{{ n }}</p>", code="const n: i32 = 6 * 7;", head=""):
    return ('<!doctype html><html><head><meta charset="utf-8">' + head +
            '<script type="application/ultra">' + code + '</script></head><body>' + body + '</body></html>')


class PipelineTests(unittest.TestCase):
    def error(self, text, code=None, **kwargs):
        with self.assertRaises(Diagnostic) as caught:
            compile_source(text, "bad.ultra.html", **kwargs)
        error = caught.exception
        if code:
            self.assertEqual(error.code, code, str(error))
        self.assertTrue(0 <= error.span.start <= len(text))
        self.assertGreaterEqual(error.span.line, 1)
        return error

    def test_typed_semantic_and_folded_ir_are_distinct(self):
        passes = compile_source(document())
        self.assertEqual(passes["semantic"]["constants"][0]["expression"]["op"], "binary")
        self.assertEqual(passes["semantic"]["constants"][0]["expression"]["type"], "i32")
        self.assertEqual(passes["optimized"]["constants"][0]["value"], 42)
        self.assertEqual(passes["scene"]["text"], "42\n")
        self.assertEqual(passes["scene"]["runtime_modules"], ["ultra_core", "gfx_ultra", "ucl"])

    def test_precedence_types_names_and_all_operators(self):
        cases = [("1 + 2 * 3", "i32", 7), ("(1 + 2) * 3", "i32", 9),
                 ("-7 / 3", "i32", -2), ("-7 % 3", "i32", -1), ("7 % -3", "i32", 1),
                 ("+9 - -1", "i32", 10), ('"Ultra" + " Native"', "string", "Ultra Native"),
                 ("true && !false || false", "bool", True), ("1 < 2", "bool", True),
                 ("2 <= 2", "bool", True), ("3 > 2", "bool", True), ("3 >= 3", "bool", True),
                 ("3 != 3", "bool", False), ('"a" == "a"', "bool", True)]
        for expression, type_, value in cases:
            with self.subTest(expression=expression):
                passes = compile_source(document(code=f"const n: {type_} = {expression};"))
                self.assertEqual(passes["optimized"]["constants"][0]["value"], value)
        passes = compile_source(document(code="const a: i32 = 5; const n: i32 = a * 2;"))
        self.assertEqual(passes["scene"]["text"], "10\n")

    def test_html_entities_in_bindings_preserve_input_offsets(self):
        passes = compile_source(document(body="<p>{{ 1 &lt; 2 }} &#65; &gt;</p>"))
        self.assertEqual(passes["scene"]["text"], "true A >\n")
        raw = document(body="<p>{{ 1 &lt; missing }}</p>")
        error = self.error(raw, "E_NAME")
        self.assertEqual(error.span.start, raw.index("missing"))

    def test_diagnostics_have_exact_line_and_column(self):
        raw = '<html>\n<head><script type="application/ultra">\nconst n: i32 = missing + 1;\n</script></head>\n<body></body></html>'
        error = self.error(raw, "E_NAME")
        self.assertEqual((error.span.line, error.span.column), (3, 16))
        self.assertEqual(error.json()["span"]["source"], "bad.ultra.html")

    def test_type_mismatch_never_coerces(self):
        cases = ["const n: i32 = true;", 'const n: i32 = 1 + "2";',
                 "const n: bool = 1 && 2;", "const n: i32 = !1;",
                 'const n: string = "a" * "b";', "const n: float = 2;"]
        for code in cases:
            with self.subTest(code=code):
                self.error(document(code=code), "E_TYPE")

    def test_duplicate_unknown_and_forward_names(self):
        for code in ("const n: i32 = 1; const n: i32 = 2;", "const n: i32 = later; const later: i32 = 1;",
                     "const i32: i32 = 0;"):
            self.error(document(code=code), "E_NAME")
        self.error(document(body='<p id="x">1</p><p id="x">2</p>'), "E_NAME")

    def test_i32_bounds_checked_arithmetic_and_c_style_division(self):
        for expression, value in (("-2147483648", -(2**31)), ("2147483647", 2**31 - 1)):
            result = compile_source(document(code=f"const n: i32 = {expression};"))
            self.assertEqual(result["optimized"]["constants"][0]["value"], value)
        for expression in ("2147483648", "2147483647 + 1", "-2147483648 - 1", "-(-2147483648)",
                           "50000 * 50000", "-2147483648 / -1", "-2147483648 % -1", "99999999999999"):
            self.error(document(code=f"const n: i32 = {expression};"), "E_OVERFLOW")
        for expression in ("3 / 0", "3 % 0"):
            self.error(document(code=f"const n: i32 = {expression};"), "E_DIV_ZERO")

    def test_short_circuit_but_type_check_dead_operands(self):
        for expression, value in (("false && (1 / 0 == 0)", False), ("true || (1 / 0 == 0)", True)):
            result = compile_source(document(code=f"const n: bool = {expression};"))
            self.assertEqual(result["optimized"]["constants"][0]["value"], value)
        self.error(document(code="const n: bool = false && 1;"), "E_TYPE")

    def test_unsupported_web_features_fail_closed(self):
        for body in ("<button>click</button>", '<div onclick="alert(1)">text</div>',
                     '<div class="x">text</div>', '<div style="display:flex">text</div>',
                     '<span style="background-color:#fff">text</span>', '<img src="x">',
                     '<script>console.log(1)</script>', '<a href="https://example.invalid">x</a>'):
            self.error(document(body=body))
        self.error('<html><head><script>1 + 2</script></head><body></body></html>', "E_SCRIPT")
        self.error(document(head="<style>body{color:red}</style>"), "E_UNSUPPORTED_TAG")

    def test_malformed_structure_and_lexer(self):
        for raw in ("<p>x</p>", "<html><body><p>x</body></html>", "<html><body><p>x</p></body>",
                    "<html><body></body><body></body></html>", "<html><head></head></html>",
                    "<html><body><p/></body></html>", "<html><body>abc < unfinished</body></html>"):
            self.error(raw)
        for code in ("let n = 1;", "const n: i32 = 1", "const n: i32 = ;", "const n: i32 = 1.5;",
                     "const n: i32 = eval(1);", "const n: i32 = 0x20;", "const n: i32 = @;"):
            self.error(document(code=code))
        self.error(document(body="<p>{{ n</p>"), "E_BINDING")
        self.error(document(body="<p>n }}</p>"), "E_BINDING")
        self.error(document(body="<p>&notarealentity;</p>"), "E_ENTITY")
        self.error(document(body="<p>&#0;</p>"), "E_ENTITY")
        self.error(document(body="<p>&lt text</p>"), "E_ENTITY")
        self.error(document(body="<![BOGUS[]]>"), "E_MARKUP")

    def test_glyph_style_and_viewport_limits_are_explicit(self):
        self.error(document(body="<p>مرحبا</p>"), "E_GLYPH")
        self.error(document(body="<p>&amp;</p>"), "E_GLYPH")
        self.error(document(body='<p style="color:red">text</p>'), "E_STYLE")
        self.error(document(), "E_VIEWPORT", width=63)
        self.error(document(body="<p>" + "word "*100 + "</p>"), "E_LAYOUT", width=64, height=64)
        result = compile_source(document(body='<p style="color:#1a3">A</p>'))
        self.assertEqual(result["scene"]["runs"][0]["color"], 0xFF11AA33)

    def test_encoding_and_resource_bounds(self):
        self.error("\x00", "E_ENCODING")
        self.error("\ud800", "E_ENCODING")
        self.error(" " * (MAX_SOURCE_BYTES+1), "E_LIMIT")
        self.error(document(code='const n: string = "\\ud800";'), "E_STRING")
        self.error(document(code='const n: string = "' + "a"*4097 + '";'), "E_STRING")
        self.error(document(body="<div>"*80+"text"+"</div>"*80), "E_LIMIT")
        self.error(document(code="const n: i32 = " + "("*80 + "1" + ")"*80 + ";"), "E_LIMIT")
        self.error(document(code="const n: i32 = " + "+".join(["1"]*100) + ";"), "E_LIMIT")

    def test_deterministic_serialization_and_numeric_codegen(self):
        raw = (ROOT / "apps/native-static/hello.ultra.html").read_text()
        first = compile_source(raw, "hello.ultra.html")
        second = compile_source(raw, "hello.ultra.html")
        self.assertEqual(canonical_json(first), canonical_json(second))
        self.assertEqual(emit_cpp(first["scene"]), emit_cpp(second["scene"]))
        code = emit_cpp(first["scene"])
        self.assertNotIn("No JavaScript engine", code)  # source rendered as bytes, never syntax
        self.assertIn("Framebuffer", code)
        self.assertIn("Application", code)

    def test_constant_folding_matches_independent_arithmetic_oracle(self):
        random_ = random.Random(20261201)
        def arithmetic(depth):
            if not depth:
                value = random_.randint(-8, 8)
                return str(value), value
            left, a = arithmetic(depth-1)
            right, b = arithmetic(depth-1)
            op = random_.choice(["+", "-", "*"])
            value = a+b if op == "+" else a-b if op == "-" else a*b
            return f"({left} {op} {right})", value
        for _ in range(200):
            expression, expected = arithmetic(3)
            result = compile_source(document(code=f"const n: i32 = {expression};"))
            self.assertEqual(result["optimized"]["constants"][0]["value"], expected)

    def test_seeded_malformed_inputs_return_diagnostics_not_crashes(self):
        random_ = random.Random(71)
        alphabet = '<>/![]{}():;=+*012abc\\"\n &-'
        for _ in range(400):
            raw = "".join(random_.choice(alphabet) for _ in range(random_.randint(0, 160)))
            for text in (raw, document(code=raw)):
                try:
                    result = compile_source(text)
                    self.assertEqual(result["scene"]["format"], "ultra.scene.v0")
                except Diagnostic:
                    pass


if __name__ == "__main__":
    unittest.main()
