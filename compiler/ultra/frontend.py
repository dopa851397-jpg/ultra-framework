"""Strict HTML-shaped syntax profile, not an HTML5 tree-construction engine.

Uses Python's HTML tokenizer; all accepted structure/attributes are validated.
Unsupported web content is rejected, never silently converted to native pixels.
"""
import html
from html.entities import html5
from html.parser import HTMLParser

from .model import Diagnostic, MAX_DEPTH, MAX_NODES, Node

PARENTS = {
    "html": {"#document"}, "head": {"html"}, "body": {"html"},
    "title": {"head"}, "meta": {"head"}, "script": {"head"},
    "div": {"body", "div"}, "p": {"body", "div"}, "h1": {"body", "div"},
    "span": {"body", "div", "p", "h1", "span"},
    "br": {"body", "div", "p", "h1", "span"},
}
VOID = {"meta", "br"}
ATTRIBUTES = {
    "html": {"lang"}, "head": set(), "body": {"id", "style"},
    "title": set(), "meta": {"charset"}, "script": {"type"},
    "div": {"id", "style"}, "p": {"id", "style"}, "h1": {"id", "style"},
    "span": {"id", "style"}, "br": set(),
}


class DocumentParser(HTMLParser):
    def __init__(self, source):
        super().__init__(convert_charrefs=False)
        self.source = source
        self.document = Node("#document", source.span(0, len(source.text)))
        self.stack = [self.document]
        self.count = 1
        self.doctype = False

    def position(self):
        line, column = self.getpos()
        return self.source.starts[line - 1] + column

    def error(self, code, message, start=None):
        raise Diagnostic(code, message, self.source.span(self.position() if start is None else start))

    def append(self, node):
        self.count += 1
        if self.count > MAX_NODES:
            self.error("E_LIMIT", f"document exceeds {MAX_NODES} nodes")
        self.stack[-1].children.append(node)

    def handle_decl(self, declaration):
        if declaration.lower() != "doctype html" or self.doctype or len(self.stack) != 1 or self.document.children:
            self.error("E_MARKUP", "only one leading <!doctype html> is accepted")
        self.doctype = True

    def unknown_decl(self, data):
        self.error("E_MARKUP", "unknown declaration is not accepted by this profile")

    def handle_pi(self, data):
        self.error("E_MARKUP", "processing instructions are not accepted")

    def handle_comment(self, data):
        # HTMLParser also sends bogus <! ... > declarations to this callback.
        # Only actual, terminated HTML comments belong to this strict profile.
        if not self.source.text[self.position():].startswith("<!--" + data + "-->"):
            self.error("E_MARKUP", "expected a terminated <!-- comment -->")

    def handle_starttag(self, tag, attributes):
        if tag not in PARENTS:
            self.error("E_UNSUPPORTED_TAG", f"<{tag}> requires a different language/web profile")
        if self.stack[-1].tag not in PARENTS[tag]:
            self.error("E_NESTING", f"<{tag}> is not allowed inside <{self.stack[-1].tag}>")
        attrs = {}
        for key, value in attributes:
            if key in attrs:
                self.error("E_ATTRIBUTE", f"duplicate attribute {key!r}")
            if key not in ATTRIBUTES[tag] or value is None:
                self.error("E_ATTRIBUTE", f"unsupported/valueless attribute {key!r} on <{tag}>")
            attrs[key] = value
        if tag == "script" and attrs != {"type": "application/ultra"}:
            self.error("E_SCRIPT", "native-static accepts only typed constants in script type=application/ultra; JavaScript needs the web profile")
        if tag == "meta" and attrs.get("charset", "").lower() != "utf-8":
            self.error("E_ATTRIBUTE", "only <meta charset=utf-8> is accepted")
        node = Node(tag, self.source.span(self.position(), self.position() + len(self.get_starttag_text())), attrs)
        self.append(node)
        if tag not in VOID:
            if len(self.stack) >= MAX_DEPTH:
                self.error("E_LIMIT", f"markup nesting exceeds {MAX_DEPTH}")
            self.stack.append(node)

    def handle_startendtag(self, tag, attrs):
        if tag not in VOID:
            self.error("E_MARKUP", f"<{tag}/> is not a void HTML element; write an explicit end tag")
        self.handle_starttag(tag, attrs)

    def handle_endtag(self, tag):
        if len(self.stack) == 1 or self.stack[-1].tag != tag:
            self.error("E_NESTING", f"unexpected </{tag}>; optional/implied end tags are not supported")
        self.stack.pop()

    def append_text(self, value, source_length=None):
        parent = self.stack[-1].tag
        if parent in {"#document", "html", "head"}:
            if value.strip():
                self.error("E_NESTING", f"text is not allowed directly in <{parent}>")
            return
        start = self.position()
        end = start + (len(value) if source_length is None else source_length)
        offsets = list(range(start, end)) if source_length is None else [start] * len(value)
        children = self.stack[-1].children
        if children and children[-1].tag == "#text":
            node = children[-1]
            node.text += value
            node.text_offsets.extend(offsets)
            node.span = self.source.span(node.span.start, end)
        else:
            self.append(Node("#text", self.source.span(start, end), text=value, text_offsets=offsets))

    def handle_data(self, data):
        if "<" in data and self.stack[-1].tag != "script":
            self.error("E_MARKUP", "unescaped '<' or unfinished markup; use &lt; for text")
        self.append_text(data)

    def handle_entityref(self, name):
        if self.source.text[self.position():self.position() + len(name) + 2] != "&" + name + ";":
            self.error("E_ENTITY", "character references require a semicolon in this profile")
        if name + ";" not in html5:
            self.error("E_ENTITY", f"unknown character reference &{name};")
        self.append_text(html.unescape("&" + name + ";"), len(name) + 2)

    def handle_charref(self, name):
        if self.source.text[self.position():self.position() + len(name) + 3] != "&#" + name + ";":
            self.error("E_ENTITY", "numeric references require a semicolon in this profile")
        try:
            number = int(name[1:], 16) if name[:1].lower() == "x" else int(name, 10)
            if number == 0 or number > 0x10FFFF or 0xD800 <= number <= 0xDFFF:
                raise ValueError()
            value = chr(number)
        except (ValueError, OverflowError):
            self.error("E_ENTITY", "invalid Unicode character reference")
        self.append_text(value, len(name) + 3)


def parse_document(source):
    parser = DocumentParser(source)
    try:
        parser.feed(source.text)
        parser.close()
    except AssertionError as exc:
        # HTMLParser rejects some malformed marked declarations with AssertionError.
        # Translate tokenizer input errors into the same source diagnostic contract.
        raise Diagnostic("E_MARKUP", "malformed HTML declaration", source.span(parser.position())) from exc
    if len(parser.stack) != 1:
        node = parser.stack[-1]
        raise Diagnostic("E_NESTING", f"unclosed <{node.tag}>", node.span)
    roots = parser.document.children
    if len(roots) != 1 or roots[0].tag != "html":
        raise Diagnostic("E_DOCUMENT", "profile requires exactly one explicit <html> root", source.span(0))
    tags = [n.tag for n in roots[0].children]
    if tags not in (["body"], ["head", "body"]):
        raise Diagnostic("E_DOCUMENT", "expected optional <head>, then exactly one <body>", roots[0].span)
    heads = [n for n in roots[0].children if n.tag == "head"]
    if heads and sum(n.tag == "title" for n in heads[0].children) > 1:
        raise Diagnostic("E_DOCUMENT", "only one title is accepted", heads[0].span)
    return roots[0]
