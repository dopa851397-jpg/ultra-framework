"""Name/type checking and target-neutral Semantic IR construction."""
import re

from .expressions import ExpressionParser
from .model import Diagnostic, I32_MAX, I32_MIN, MAX_DEPTH, MAX_STRING, PROFILE


def typed_expression(expr, symbols, depth=0):
    if depth >= MAX_DEPTH:
        raise Diagnostic("E_LIMIT", "expression tree exceeds semantic depth limit", expr.span)
    ir = {"op": expr.op, "span": expr.span.json()}
    if expr.op == "literal":
        type_, value = expr.value
        if type_ == "i32" and not I32_MIN <= value <= I32_MAX:
            raise Diagnostic("E_OVERFLOW", "i32 literal is out of range", expr.span)
        if type_ == "string" and (len(value) > MAX_STRING or any(0xD800 <= ord(c) <= 0xDFFF or c == "\x00" for c in value)):
            raise Diagnostic("E_STRING", "string exceeds limit or contains NUL/surrogate", expr.span)
        ir.update(type=type_, value=value)
    elif expr.op == "ref":
        if expr.value not in symbols:
            raise Diagnostic("E_NAME", f"unknown/forward constant {expr.value!r}", expr.span)
        ir.update(type=symbols[expr.value], name=expr.value)
    elif expr.op == "unary":
        # Accept the one boundary literal whose positive form is not an i32.
        if expr.value == "-" and expr.left.op == "literal" and expr.left.value == ("i32", 2 ** 31):
            return {"op": "literal", "type": "i32", "value": I32_MIN, "span": expr.span.json()}
        operand = typed_expression(expr.left, symbols, depth + 1)
        expected = "bool" if expr.value == "!" else "i32"
        if operand["type"] != expected:
            raise Diagnostic("E_TYPE", f"{expr.value} requires {expected}", expr.span)
        ir.update(type=expected, operator=expr.value, operand=operand)
    else:
        left = typed_expression(expr.left, symbols, depth + 1)
        right = typed_expression(expr.right, symbols, depth + 1)
        a, b, op = left["type"], right["type"], expr.value
        if a != b:
            raise Diagnostic("E_TYPE", f"{op} operands have different types: {a}, {b}", expr.span)
        if op in ("==", "!="):
            result = "bool"
        elif op in ("&&", "||") and a == "bool":
            result = "bool"
        elif op in ("<", "<=", ">", ">=") and a == "i32":
            result = "bool"
        elif op == "+" and a == "string":
            result = "string"
        elif op in ("+", "-", "*", "/", "%") and a == "i32":
            result = "i32"
        else:
            raise Diagnostic("E_TYPE", f"operator {op} does not accept {a}", expr.span)
        ir.update(type=result, operator=op, left=left, right=right)
    return ir


def parse_color(value, span):
    if not re.fullmatch(r"#[0-9a-fA-F]{3}(?:[0-9a-fA-F]{3})?", value):
        raise Diagnostic("E_STYLE", "profile colors must be #rgb or #rrggbb", span)
    digits = value[1:]
    if len(digits) == 3:
        digits = "".join(c * 2 for c in digits)
    return 0xFF000000 | int(digits, 16)


def node_style(node):
    style = {}
    for declaration in node.attrs.get("style", "").split(";"):
        if not declaration.strip():
            continue
        if ":" not in declaration:
            raise Diagnostic("E_STYLE", "expected a CSS property:value declaration", node.span)
        property_, value = (s.strip() for s in declaration.split(":", 1))
        property_ = property_.lower()
        if property_ != "color" and not (property_ == "background-color" and node.tag == "body"):
            raise Diagnostic("E_STYLE", f"unsupported property {property_!r} on <{node.tag}> in native-static-v0", node.span)
        style[property_] = parse_color(value, node.span)
    return style


def text_parts(node, source, symbols):
    # Preserve original character offsets through HTML entity expansion so
    # diagnostics refer to the input, not the length of decoded text.
    text, parts, pos = node.text, [], 0
    while pos < len(text):
        start = text.find("{{", pos)
        if start < 0:
            if "}}" in text[pos:]:
                raise Diagnostic("E_BINDING", "unmatched binding terminator", node.span)
            parts.append({"literal": text[pos:]})
            break
        if "}}" in text[pos:start]:
            raise Diagnostic("E_BINDING", "unmatched binding terminator", node.span)
        if start > pos:
            parts.append({"literal": text[pos:start]})
        end = text.find("}}", start + 2)
        if end < 0:
            raise Diagnostic("E_BINDING", "unclosed {{ expression }} binding", node.span)
        expr = ExpressionParser(text[start + 2:end], source, node.span.start + start + 2,
                                node.text_offsets[start + 2:end]).expression()
        parts.append({"expression": typed_expression(expr, symbols)})
        pos = end + 2
    return parts


def analyze(document, source, source_sha256):
    declarations, symbols = [], {}
    for head in (n for n in document.children if n.tag == "head"):
        for script in (n for n in head.children if n.tag == "script"):
            text = "".join(n.text for n in script.children)
            offset = script.children[0].span.start if script.children else script.span.end
            for declaration in ExpressionParser(text, source, offset).declarations():
                name, type_, span = declaration["name"], declaration["type"], declaration["span"]
                if name in symbols:
                    raise Diagnostic("E_NAME", f"duplicate constant {name!r}", span)
                if type_ not in ("i32", "bool", "string"):
                    raise Diagnostic("E_TYPE", f"unknown scalar type {type_!r}", span)
                expression = typed_expression(declaration["expression"], symbols)
                if expression["type"] != type_:
                    raise Diagnostic("E_TYPE", f"constant {name!r} expects {type_}, got {expression['type']}", span)
                declarations.append({"name": name, "type": type_, "expression": expression, "span": span.json()})
                symbols[name] = type_
                if len(declarations) > 256:
                    raise Diagnostic("E_LIMIT", "at most 256 constants per document", span)
    ids = set()
    def lower(node):
        if node.tag == "#text":
            return {"tag": "#text", "parts": text_parts(node, source, symbols), "span": node.span.json()}
        if "id" in node.attrs:
            if not node.attrs["id"] or node.attrs["id"] in ids:
                raise Diagnostic("E_NAME", "element id must be nonempty and unique", node.span)
            ids.add(node.attrs["id"])
        return {"tag": node.tag, "id": node.attrs.get("id"), "style": node_style(node),
                "children": [lower(n) for n in node.children], "span": node.span.json()}
    body = next(n for n in document.children if n.tag == "body")
    return {"format": "ultra.semantic.v0", "profile": PROFILE, "source_sha256": source_sha256,
            "constants": declarations, "document": lower(body)}
