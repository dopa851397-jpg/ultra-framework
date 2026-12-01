"""Checked constant folding, preserving typed semantic IR as a separate artifact."""
from .model import Diagnostic, I32_MIN, I32_MAX, MAX_STRING, Span


def failure(code, message, expr):
    raise Diagnostic(code, message, Span(**expr["span"]))


def evaluate(expr, values):
    op = expr["op"]
    if op == "literal":
        result = expr["value"]
    elif op == "ref":
        result = values[expr["name"]]
    elif op == "unary":
        operand = evaluate(expr["operand"], values)
        result = not operand if expr["operator"] == "!" else -operand if expr["operator"] == "-" else operand
    else:
        operator = expr["operator"]
        a = evaluate(expr["left"], values)
        if operator == "&&" and not a:
            return False
        if operator == "||" and a:
            return True
        b = evaluate(expr["right"], values)
        if operator in ("/", "%"):
            if b == 0:
                failure("E_DIV_ZERO", "division/remainder by zero", expr)
            quotient = (abs(a) // abs(b)) * (-1 if (a < 0) != (b < 0) else 1)
            if not I32_MIN <= quotient <= I32_MAX:
                failure("E_OVERFLOW", "i32 division overflows", expr)
            result = quotient if operator == "/" else a - quotient * b
        elif operator == "+": result = a + b
        elif operator == "-": result = a - b
        elif operator == "*": result = a * b
        elif operator == "==": result = a == b
        elif operator == "!=": result = a != b
        elif operator == "<": result = a < b
        elif operator == "<=": result = a <= b
        elif operator == ">": result = a > b
        elif operator == ">=": result = a >= b
        elif operator == "&&": result = bool(a and b)
        elif operator == "||": result = bool(a or b)
        else: failure("E_IR", "unknown typed operator", expr)
    if expr["type"] == "i32" and not I32_MIN <= result <= I32_MAX:
        failure("E_OVERFLOW", "constant expression overflows i32", expr)
    if expr["type"] == "string" and len(result) > MAX_STRING:
        failure("E_LIMIT", "folded string exceeds limit", expr)
    return result


def fold(semantic):
    values, constants = {}, []
    for declaration in semantic["constants"]:
        value = evaluate(declaration["expression"], values)
        values[declaration["name"]] = value
        constants.append({"name": declaration["name"], "type": declaration["type"], "value": value,
                          "span": declaration["span"]})
    def visit(node):
        if node["tag"] == "#text":
            chunks = []
            for part in node["parts"]:
                if "literal" in part:
                    chunks.append(part["literal"])
                else:
                    value = evaluate(part["expression"], values)
                    chunks.append(("true" if value else "false") if isinstance(value, bool) else str(value))
            return {"tag": "#text", "text": "".join(chunks), "span": node["span"]}
        return {**node, "children": [visit(child) for child in node["children"]]}
    return {"format": "ultra.constants.v0", "profile": semantic["profile"],
            "source_sha256": semantic["source_sha256"], "constants": constants,
            "document": visit(semantic["document"])}
