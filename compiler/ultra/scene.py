"""Lower constant document IR to deterministic, CPU-neutral text scene IR.

This profile's layout is documented monospace flow, NOT browser CSS layout.
The graphics backend is the existing UltraGFX 5x7 rasterizer.
"""
import re

from .model import Diagnostic, Span

# Matches the existing UltraGFX font; lowercase uses uppercase glyph shapes.
GLYPHS = set(" !'()*+,-./:<=>?%_0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")


class Layout:
    def __init__(self, width, height, span):
        if not 64 <= width <= 2048 or not 64 <= height <= 2048:
            raise Diagnostic("E_VIEWPORT", "viewport dimensions must be in [64,2048]", Span(**span))
        self.width, self.height = width, height
        self.x, self.y, self.padding = 16, 16, 16
        self.line_scale = 2
        self.pending_space = False
        self.runs, self.lines, self.line = [], [], ""
        self.total_chars = 0

    def newline(self, gap=0, force=False):
        if self.line or force:
            self.lines.append(self.line.rstrip())
            self.y += 10 * self.line_scale + gap
        self.x, self.line, self.pending_space, self.line_scale = self.padding, "", False, 2

    def emit(self, text, scale, color, span):
        if self.y + 7 * scale > self.height - self.padding:
            raise Diagnostic("E_LAYOUT", "content exceeds the explicit viewport; increase --height", Span(**span))
        if self.runs and all(self.runs[-1][key] == value for key, value in
                             (("y", self.y), ("scale", scale), ("color", color))):
            previous = self.runs[-1]
            if previous["x"] + 6 * scale * len(previous["text"]) == self.x:
                previous["text"] += text
            else:
                self.runs.append({"x": self.x, "y": self.y, "scale": scale, "color": color, "text": text, "span": span})
        else:
            self.runs.append({"x": self.x, "y": self.y, "scale": scale, "color": color, "text": text, "span": span})
        self.x += 6 * scale * len(text)
        self.line += text
        self.line_scale = max(self.line_scale, scale)

    def text(self, text, scale, color, span):
        for c in text:
            if c not in "\t\n\r\f " and c not in GLYPHS:
                raise Diagnostic("E_GLYPH", "native-static-v0 font lacks this character; only the documented ASCII glyph subset is supported (no Unicode shaping)", Span(**span))
        self.total_chars += len(text)
        if self.total_chars > 65536:
            raise Diagnostic("E_LIMIT", "rendered text exceeds 65536 characters", Span(**span))
        advance = 6 * scale
        capacity = (self.width - 2 * self.padding) // advance
        if capacity < 1:
            raise Diagnostic("E_LAYOUT", "viewport too narrow for this text scale", Span(**span))
        for token in re.findall(r"[\t\r\n\f ]+|[^\t\r\n\f ]+", text):
            if token[0] in "\t\r\n\f ":
                self.pending_space = bool(self.line)
                continue
            remaining = (self.width - self.padding - self.x) // advance
            if self.line and (len(token) + int(self.pending_space) > remaining):
                self.newline()
            if self.pending_space and self.line:
                self.emit(" ", scale, color, span)
            self.pending_space = False
            while token:
                room = (self.width - self.padding - self.x) // advance
                if room <= 0:
                    self.newline()
                    room = capacity
                part, token = token[:room], token[room:]
                self.emit(part, scale, color, span)
                if token:
                    self.newline()


def lower_scene(optimized, width=640, height=360):
    body = optimized["document"]
    layout = Layout(width, height, body["span"])
    background = body["style"].get("background-color", 0xFFFFFFFF)
    def visit(node, color=0xFF111111, scale=2):
        tag = node["tag"]
        if tag == "#text":
            layout.text(node["text"], scale, color, node["span"])
            return
        color = node["style"].get("color", color)
        if tag == "br":
            layout.newline(force=True)
            return
        block = tag in ("h1", "p", "div")
        if block and layout.line:
            layout.newline(gap=8)
        if tag == "h1":
            scale = 3
        for child in node["children"]:
            visit(child, color, scale)
        if block:
            layout.newline(gap=8)
    visit(body)
    layout.newline()
    return {"format": "ultra.scene.v0", "profile": optimized["profile"],
            "source_sha256": optimized["source_sha256"], "viewport": {"width": width, "height": height},
            "background": background, "runs": layout.runs,
            "text": "\n".join(layout.lines) + ("\n" if layout.lines else ""),
            "runtime_modules": ["ultra_core", "gfx_ultra", "ucl"],
            "limits": ["static constants only", "ASCII glyph subset; lowercase uses uppercase shapes", "monospace flow, not CSS layout", "no JavaScript or DOM"]}
