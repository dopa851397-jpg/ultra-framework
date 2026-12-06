"""A small typed-constant language with an actual lexer and precedence parser."""
from dataclasses import dataclass
import json
import re

from .model import Diagnostic, Expr, MAX_DEPTH


@dataclass(frozen=True)
class Token:
    kind: str
    value: object
    start: int
    end: int


PRECEDENCE = {"||": 1, "&&": 2, "==": 3, "!=": 3, "<": 4, "<=": 4, ">": 4, ">=": 4,
              "+": 5, "-": 5, "*": 6, "/": 6, "%": 6}


def lex(text, source, offset, positions=None):
    def absolute(i):
        if positions is None:
            return offset + i
        return positions[i] if i < len(positions) else (positions[-1] + 1 if positions else offset)
    tokens = []
    i = 0
    decoder = json.JSONDecoder()
    while i < len(text):
        start = i
        if text[i].isspace():
            i += 1
            continue
        if text.startswith("//", i):
            end = text.find("\n", i)
            i = len(text) if end == -1 else end
            continue
        if text[i] == '"':
            try:
                value, count = decoder.raw_decode(text[i:])
            except ValueError as exc:
                raise Diagnostic("E_STRING", "expected a JSON-style double-quoted string", source.span(absolute(i))) from exc
            kind = "string"
            i += count
        elif text[i].isascii() and text[i].isdigit():
            m = re.match(r"[0-9]+", text[i:])
            raw = m.group(0)
            if len(raw) > 10:
                raise Diagnostic("E_OVERFLOW", "integer literal exceeds i32 range", source.span(absolute(i)))
            value, kind = int(raw, 10), "i32"
            i += len(raw)
        elif text[i].isascii() and (text[i].isalpha() or text[i] == "_"):
            m = re.match(r"[A-Za-z_][A-Za-z0-9_]*", text[i:])
            value, kind = m.group(0), "name"
            i += len(value)
            if value in ("true", "false"):
                kind, value = "bool", value == "true"
        else:
            value = text[i:i + 2] if text[i:i + 2] in PRECEDENCE else text[i]
            if value not in PRECEDENCE and value not in ("!", "(", ")", ":", "=", ";"):
                raise Diagnostic("E_TOKEN", f"unexpected character {text[i]!r}", source.span(absolute(i)))
            kind = value
            i += len(value)
        tokens.append(Token(kind, value, absolute(start), absolute(i - 1) + 1))
        if len(tokens) > 8192:
            raise Diagnostic("E_LIMIT", "constant language exceeds 8192 tokens", source.span(absolute(start)))
    tokens.append(Token("eof", None, absolute(len(text)), absolute(len(text))))
    return tokens


class ExpressionParser:
    def __init__(self, text, source, offset=0, positions=None):
        self.source, self.tokens, self.index = source, lex(text, source, offset, positions), 0

    def peek(self):
        return self.tokens[self.index]

    def take(self, kind=None, value=None):
        token = self.peek()
        if (kind is not None and token.kind != kind) or (value is not None and token.value != value):
            raise Diagnostic("E_SYNTAX", f"expected {value or kind}, got {token.value!r}", self.source.span(token.start, token.end))
        self.index += 1
        return token

    def expr(self, minimum=0, depth=0):
        if depth >= MAX_DEPTH:
            raise Diagnostic("E_LIMIT", "expression nesting limit exceeded", self.source.span(self.peek().start))
        token = self.take()
        span = self.source.span(token.start, token.end)
        if token.kind in ("i32", "string", "bool"):
            node = Expr("literal", span, (token.kind, token.value))
        elif token.kind == "name":
            node = Expr("ref", span, token.value)
        elif token.kind in ("-", "+", "!"):
            node = Expr("unary", span, token.kind, self.expr(7, depth + 1))
        elif token.kind == "(":
            node = self.expr(0, depth + 1)
            self.take(")")
        else:
            raise Diagnostic("E_SYNTAX", "expected an expression", span)
        while self.peek().kind in PRECEDENCE and PRECEDENCE[self.peek().kind] >= minimum:
            op = self.take()
            right = self.expr(PRECEDENCE[op.kind] + 1, depth + 1)
            node = Expr("binary", self.source.span(op.start, op.end), op.kind, node, right)
        return node

    def expression(self):
        result = self.expr()
        self.take("eof")
        return result

    def declarations(self):
        out = []
        while self.peek().kind != "eof":
            self.take("name", "const")
            name = self.take("name")
            if name.value in ("const", "i32", "bool", "string"):
                raise Diagnostic("E_NAME", "reserved name cannot be declared", self.source.span(name.start, name.end))
            self.take(":")
            type_token = self.take("name")
            self.take("=")
            expression = self.expr()
            self.take(";")
            out.append({"name": name.value, "type": type_token.value, "expression": expression,
                        "span": self.source.span(name.start, name.end)})
            if len(out) > 256:
                raise Diagnostic("E_LIMIT", "at most 256 constants per document", out[-1]["span"])
        return out
