"""Source locations and syntax nodes shared by the Ultra compiler passes."""
from bisect import bisect_right
from dataclasses import asdict, dataclass, field

PROFILE = "native-static-v0"
MAX_SOURCE_BYTES = 256 * 1024
MAX_NODES = 4096
MAX_DEPTH = 64
MAX_STRING = 4096
I32_MIN, I32_MAX = -(2 ** 31), 2 ** 31 - 1


@dataclass(frozen=True)
class Span:
    source: str
    start: int
    end: int
    line: int
    column: int

    def json(self):
        return asdict(self)


class Diagnostic(Exception):
    def __init__(self, code, message, span):
        super().__init__(message)
        self.code, self.message, self.span = code, message, span

    def json(self):
        return {"severity": "error", "code": self.code, "message": self.message, "span": self.span.json()}

    def __str__(self):
        p = self.span
        return f"{p.source}:{p.line}:{p.column}: error {self.code}: {self.message}"


class Source:
    def __init__(self, text, name="<input>"):
        self.text, self.name = text, name
        self.starts = [0] + [i + 1 for i, c in enumerate(text) if c == "\n"]
        try:
            size = len(text.encode("utf-8"))
        except UnicodeError as exc:
            raise Diagnostic("E_ENCODING", "source must be valid UTF-8 without surrogates", self.span(0)) from exc
        if size > MAX_SOURCE_BYTES:
            raise Diagnostic("E_LIMIT", f"source exceeds {MAX_SOURCE_BYTES} UTF-8 bytes", self.span(0))
        if "\x00" in text:
            raise Diagnostic("E_ENCODING", "NUL is not permitted in source", self.span(text.index("\x00")))

    def span(self, start, end=None):
        start = max(0, min(start, len(self.text)))
        line = bisect_right(self.starts, start) - 1
        return Span(self.name, start, min(len(self.text), start + 1 if end is None else end),
                    line + 1, start - self.starts[line] + 1)


@dataclass
class Node:
    tag: str
    span: Span
    attrs: dict = field(default_factory=dict)
    children: list = field(default_factory=list)
    text: str = ""
    text_offsets: list = field(default_factory=list)


@dataclass
class Expr:
    op: str
    span: Span
    value: object = None
    left: object = None
    right: object = None
