#!/usr/bin/env python3
"""Differential test of the Ultra HTML parser against a reference parser.

Development-only tool. The reference parser (parse5, an npm package) is NOT a
dependency of Ultra and is never linked into the product: it is used here only
to cross-check tree construction while the engine is being written. The engine
side is always the repository's own parser, built through UBuild.

    npm install --prefix /tmp/oracle8 parse5@8
    python3 tools/engine/difftest_html.py --parse5 /tmp/oracle8/node_modules
    python3 tools/engine/difftest_html.py --samples 20000 --seed 7

The tool exits with status 1 when a compared sample parses differently, or when
the engine dumper crashes on a sample.

Samples are grouped as follows:

* compared: the dumps of both parsers must be identical;
* known gap: template contents and foreign content (SVG / MathML) are not
  implemented by the engine yet, so the samples are skipped;
* reference deviation (by sample text): parse5 still implements the "in select"
  and "in select in table" insertion modes, which the current HTML Standard and
  Chromium no longer have (select handling moved into "in body"), and it still
  switches to the "text" insertion mode for <plaintext>. Those samples are
  skipped and covered by unit tests derived from the standard instead;
* reference deviation (attributed): a mismatch on a sample that contains a
  </tbody>, </tfoot> or </thead> end tag is attributed to parse5's legacy "in
  row" rule when both parsers agree on the same sample with those end tags
  removed. parse5 pops the row for such an end tag when *any* row is in table
  scope; the standard (and Chromium) require an element with the same tag name
  as the token to be in table scope. The attributed samples are listed, not
  counted as failures.
"""

from __future__ import annotations

import argparse
import json
import os
import random
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DUMPER_JS = Path(__file__).resolve().with_name("difftest_html.js")
ENGINE_DUMP = ROOT / "build" / "engine_html_dump" / "engine_html_dump"

# --------------------------------------------------------------------------
# Fixed corpus: hand-written samples that exercise every insertion mode the
# engine implements. Kept in sync with engine/tests/html_tests.cpp by intent,
# not by code: this corpus is about agreement with the reference parser.
# --------------------------------------------------------------------------

FIXED = [
    # --- document structure -------------------------------------------------
    "", "hi", "<p>hi", "  \n <html lang=ar dir=rtl>", "<html>", "<html><body>", "<html><head><body>",
    "<head>", "<body>", "<html><head></head><body>", "<html></html>", "<head></head><body></body>",
    "<!doctype html><html><head><title>x</title></head><body><p>hi</p></body></html>",
    "<!doctype html><p>ok", "<!-- c --><html><!-- in head --><body><!-- in body -->",
    "<html><head><!-- h --></head><body><!-- b --></body>", "<html><!--x-->",
    "<html><head></head><!--x--><body></body>", "<body><!--x--></body>",
    "<head><meta charset=utf-8><link rel=stylesheet href=a.css></head>",
    "<head><title></title><base href=/></head>",
    "<head><meta><title>a</title><style>b</style><script>c</script></head>",
    "<body>a</body>b", "<body><p>a</body>b", "<body>a</body><!-- c -->",
    "<body>a</body></html><!-- d -->", "<body>a</body><p>b", "<body>a</body><html lang=x>",
    "<body>a</body></html><p>b", "<body>a</body></body>", "<body></body></html>x",
    "<!doctype html><html><head></head><body></body></html><!--x-->",
    "<body><body class=x>", "<html lang=en><html dir=rtl>", "<title>a</title><body>b",
    "<body><title>a</title>b", "<body><style>a</style>", "<body><script>a</script>",
    "<body><link rel=x><meta><base>", "<body><noframes>a</noframes>",
    "<head><noframes>a</noframes>", "<head><noscript><link></noscript>",
    "<frameset><frame src=a></frameset>", "<frameset><frame></frameset><noframes>x</noframes>",
    "<body><frameset>", "<p><frameset>", "<frameset></frameset><p>x", "<body>a</body><frameset>",
    "<frameset><frame></frameset><p>a", "<frameset><frame></frameset></frameset>",
    "<frameset></frameset></html>x", "<frameset><frame></frameset><body>",
    "<frameset><noframes>a</noframes></frameset>",
    "<frameset><frame><frameset><frame></frameset></frameset>",
    "<frameset><frame></frameset><!--c-->", "<frameset><frame></frameset></html><!--c-->",
    "<frameset><frame></frameset></html><p>x", "<html><frameset><frame></frameset></html>",
    "<p>a<frameset><frame></frameset>",
    # --- elements -----------------------------------------------------------
    "<br><img src=a>", "a</br>b", "<image src=a>", "<p>a<p>b", "<div><p>a</div>b",
    "<ul><li>a<li>b</ul>", "<ul><li>a<ul><li>b</ul><li>c</ul>", "<dl><dt>a<dd>b<dt>c</dl>",
    "<h1>a<h2>b</h2>", "<body></p>", "<p>a</p></p>", "<a href=x>1<a href=y>2",
    "<button>a<button>b", "<pre>\nhi</pre>", "<textarea>\n<b>&amp;</textarea>",
    "<p ID=A id=b class='x y' data-x=1>", "<DIV><SPAN>x</SPAN></DIV>", "<p>a<div>b</div>c",
    "<p><div>b", "<li>a<li>b", "<dt>a<dd>b", "<form><form>", "<form><div><form>",
    "<nobr>a<nobr>b", "<applet><b>x</applet>y", "<marquee><p>x</marquee>",
    "<object><p>x</object>", "<p><button><button>", "<hr>", "<p>a<hr>b",
    "<input type=hidden><input>", "<keygen>", "<wbr>", "<embed>", "<area>", "<param>",
    "<source>", "<track>", "<bgsound>", "<basefont>", "<menu><li>a", "<dir><li>a", "<center>a",
    "<address>a", "<article><section>a", "<details><summary>a", "<dialog>a",
    "<figure><figcaption>a", "<hgroup><h1>a<h2>b", "<search>a", "<listing>\nx</listing>",
    "<xmp><b></xmp>", "<iframe><b></iframe>", "<noembed><b></noembed>", "<noscript><b></noscript>",
    "<plaintext><b>&amp;", "<pre><plaintext><b>x", "<p>a<plaintext>b", "<h1>a</h2>b",
    "<h1><h2>a</h1>b", "<p>a</div>b", "<div>a</p>b", "<span>a</span></span>", "<b>a</b></b>",
    "<li>a</li></li>", "<table></table>x", "<p>a<b>b<i>c</p>d</i>e",
    # --- raw text and script data ------------------------------------------
    "<style>a < b & c</style>", "<script>if (a<b) x=\"</scr\"+\"ipt>\";</script>",
    "<script><!--<script></script>--></script>", "<body><script>var s = '<b>';</script>",
    "<p>a<noscript><b></noscript>", "<script>a</script >", "<script>a</scriptx>",
    "<script>a</scri</script>", "<style>a</st", "<textarea>a</textare", "<title>a</tit",
    "<script>", "<style>", "<textarea>", "<title>", "<script></script></script>",
    "<script><!--</script>", "<script><!--<script>--></script>",
    "<script>\"</script>\"</script>", "<script>var a = 1 < 2 && 3 > 2;</script>",
    "<style>/* </styl> */</style>", "<textarea></textarea></textarea>",
    # --- formatting elements ------------------------------------------------
    "<p><b>bold <i>both</b> italic</i></p>", "<p><b>bold</p><p>still bold</p>",
    "<b><p>x</b>y</p>", "<b class=x><p>y</b>z</p>", "<b>1<i>2</b>3</i>",
    "<a>1<p>2<a>3</a>4</p>5</a>", "<table><b>x</b></table>", "<table>a</table>",
    "<b><i><a><s><tt><p>x", "<font color=red><p>x</font>y", "<a><b><a>", "<b><p></b></p>",
    "<a><div></a></div>", "<b>1<p>2</b>3</p>4", "<a>1<div>2</a>3</div>4",
    "<p><b>1<i>2</b>3</i>4</p>", "<b><p><i><a><s><tt><div>x", "<a><p></a></p>",
    "<b><b><b><b><b><b><b><b><b><b><p>x</b>", "<a>1<b>2<a>3</a>4</b>5</a>",
    "<nobr>a<nobr>b<nobr>c", "<p><nobr>1<nobr>2</nobr>3", "<i><p>a</i>b</p>c",
    "<b><table><tr><td>x</td></tr></table></b>", "<b><table>x</table>y</b>",
    "<a><b><i><u><s><p>x</a>y</b>z</i>w</u>v</s>u",
    # --- tables -------------------------------------------------------------
    "<table><tr><td>a<td>b</table>",
    "<table><thead><tr><th>h</th></tr></thead><tbody><tr><td>d</td></tr></tbody></table>",
    "<table><caption>c</caption><colgroup><col><col></colgroup></table>",
    "<table><tr><td>a</td></tr><tr><td>b</td></tr></table>", "<table><td>a</table>",
    "<table><p>x</p></table>", "<table><tr><td><select><option>x</select></td></tr></table>",
    "<table>", "</table>", "<table></table></table>", "<table><table>", "<table><tr>",
    "<table><tr></tr>", "<table><tr></tr></table>", "<table><td>", "<table><td></td>",
    "<table><th>a<th>b", "<table><tr><td>a<tr><td>b",
    "<table><tr><td>a</td><td>b</tr><tr><td>c", "<table><tbody><tr><td>a</table>",
    "<table><tbody><tbody>", "<table><thead><tbody><tfoot>", "<table><tfoot><tr><td>a",
    "<table><col>", "<table><col><col>", "<table><colgroup>", "<table><colgroup><col></colgroup><col>",
    "<table><colgroup></colgroup>", "<table><colgroup>a</colgroup>", "<table><colgroup><tr>",
    "<table><caption>", "<table><caption>a", "<table><caption><table>", "<table><caption><tr>",
    "<table><caption></caption>", "<table><caption></caption><tr><td>a",
    "<table><tr><td><caption>", "<table><tr><td></td><td>", "<table><tr><td></th>",
    "<table><tr></td>", "<table><tr><td>a</tr></table>", "<table><tr><td>a</table>",
    "<table><tr><td>a</tbody>", "<table><tr><td>a</thead>",
    "<table><tbody><tr><td>a</td></tr></tbody><tr>", "<table><tbody></tbody>",
    "<table><tbody></table>", "<table><tbody><td>a",
    "<table><tbody><tr><th>a<tbody><tr><th>b", "<table><tr><td><table><tr><td>b",
    "<table><tr><td><table></table>", "<table><tr><td>a</td><table>", "<table><tr><table>",
    "<table><tr><td><tr>", "<table><tr><td><td>", "<table><tr><td><th>",
    "<table><tr><td><tbody>", "<table><tr><td><caption>", "<table><tr><td><colgroup>",
    "<table><tr><td><col>", "<table>a<tr><td>b", "<table> a <tr><td>b",
    "<table>\n<tr>\n<td>a", "<table><tr><td>a</td></tr> b </table>",
    "<table><tr><td>a</td></tr><b>x</b></table>", "<table><tr><td>a</td></tr><table>",
    "<table><form></form></table>", "<table><form><input></form></table>",
    "<table><input type=hidden><input>", "<table><input type=hidden><tr><td>a",
    "<table><style>a</style><script>b</script><tr><td>c", "<table><tr><style>a</style><td>b",
    "<table><tr><td><style>a</style>b", "<table><tr><td>a<!--c--></td></tr></table>",
    "<table><!--c--><tr><td>a", "<table><tr><td>a</td></tr><!--c--></table>",
    "<table><tr><td><b>x</td>y</tr></table>", "<table><tr><td><b>x</table>y",
    "<table><tr><td><p>x</table>y", "<table><tr><td><a>1<p>2</a>3</table>",
    "<table><caption><b>x</caption>y</table>", "<table><caption><b>x</table>y",
    "<table><tr><td><table><caption>x</caption></table>",
    "<table><tr><td>a</td></tr></table></table>", "<table><tr><td>a</td></tr></table><table><tr><td>b",
    "<table><tbody><tr><td>a</td></tr><tfoot><tr><td>b",
    "<table><tr><td>a<td>b<tr><td>c<td>d", "<table><tr><th>a<td>b<th>c",
    "<table><tr><td>a</th><td>b", "<table><td><td>", "<table><tr><td><select></td>",
    "<table><tr><td><select><option>a</select><option>b", "<table><select><option>a</select>",
    "<table><tr><select><option>a</select><td>b",
    "<table><tr><td>a<select><option>b</select></td></tr></table>",
    "<table><tr><td><select><table>", "<table><tr><td><select></table>",
    "<table><tr><td><select><td>", "<table><tr><td><select></td>x",
    "<table><tr><td><select></tr></table>", "<table><caption><table><tr><td>a",
    "<table><caption>a<tbody><tr><td>b", "<table><colgroup><col><tr><td>a",
    "<table><colgroup></colgroup><tr><td>a", "<table><tbody><tr><td>a</td><td>b</tbody><tr>",
    "<table><tr><td>a</td></tr></tbody></table>", "<table><tr><td>a</td></tr></thead>",
    "<table><tr><td>a</td></tr></tfoot>", "<table><tr><td>a</td></tr></caption>",
    "<table><tr><td>a</td></tr></colgroup>", "<table><tr><td>a</td></tr></col>",
    "<table><tr><td>a</td></tr></body>", "<table><tr><td>a</td></tr></html>",
    "<table><tr><td>a</td></tr><template>", "<table><tr><td> </td><td>\n</td></tr></table>",
    "<table> <tbody> <tr> <td> a </td> </tr> </tbody> </table>",
    # --- select -------------------------------------------------------------
    "<select><option>a<option>b</select>", "<select><option>a<optgroup><option>b</select>",
    "<select><table>", "<select><table><tr><td>a", "<select><tr>", "<select></table>",
    "<select><option><table>", "<select><input>", "<select><textarea>", "<select><select>",
    "<select><optgroup><option>a<optgroup><option>b", "<select><option>a</optgroup>",
    "<select><hr><option>a", "<select><optgroup><hr>", "<select><option>a<optgroup>b</optgroup>c",
    "<select>a</select>b", "<select></select></select>", "<select><option>a</option></option>",
    "<select><b>x</b>", "<select><div>x</div>", "<select><script>a</script>",
    "<select><style>a</style>", "<select><!--c-->", "<select>\n a \n",
    "<select><option>a<optgroup></option>b", "<select><caption>", "<select><td>",
    "<select><tbody>", "<select><colgroup>", "<select><col>", "<select><th>",
    "<select><thead>", "<select><tfoot>", "<select></body>", "<select></html>",
    "<select></tr>", "<select></td>", "<select></caption>", "<select></tbody>",
    # --- tokenizer edge cases ----------------------------------------------
    "a<b>c", "a<b", "a<1b>", "<!-->", "<!--->", "<!-- a -- b -->", "<!-- a --!>",
    "<!-- <!-->", "<!-- x", "<?pi?>", "</ >", "<!bogus>", "<![CDATA[x]]>", "<!doctype>",
    "<!doctype html bogus>", "<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01//EN\" \"http://x\">",
    "<!DOCTYPE html SYSTEM 'about:legacy-compat'>", "&amp;&lt;&gt;&quot;&apos;", "&notit;",
    "&noti", "&NotEqualTilde;", "&unknown;", "&#0;&#xD800;&#x110000;&#x80;&#129;&#x9F;",
    "&#65;&#x42;", "&amp", "&ampx", "a & b", "<a href='?a=1&amp=2'>", "<a href='?a=1&amp;'>",
    "<a title='&noti'>", "<a title='&amp'>", "<a href=x HREF=y>", "<a href=\"x\"y>",
    "<a b = c >", "<a href=/foo>", "<br/>", "<a b/>", "<a b=c/>", "<a b='c'd=e>", "<a b= c>",
    "<a/b>", "<a b=\"c", "<a b='c", "<a b=c", "</a b>", "</a/>", "<A HREF=X>", "<p\n\tid\n=\nx\n>",
    "<p id = 'x' >", "<p id>", "<p id=>", "<p =x>", "<p id=\"\">", "<p id=''>",
    "<p id=\"a\" id=\"b\">", "<p a=1 a=2 a=3>", "<p a=1 b=2 a=3>", "<p>éا😀</p>",
    "<p>\0</p>", "<a b=\0>", "<!--\0-->", "<!DOCTYPE \0>", "<p title='\0'>",
    "<script>\0</script>", "<style>\0</style>", "<textarea>\0</textarea>", "<title>\0</title>",
    "<xmp>\0</xmp>", "<plaintext>\0", "<p>a\r\nb\rc\nd</p>", "<pre>\r\nx</pre>", "<pre>\nx</pre>",
    "<pre>\n\nx</pre>", "<textarea>\n\nx</textarea>", "<pre><pre>\nx</pre></pre>", "<p>\n",
    " \n\t<p>", "<body> \n </body>", "<html> \n </html>", "<head> \n </head>",
    "<p title=\"a&quot;b&amp;c\">x &lt; y &nbsp; z</p><br>",
    "<p title='a\"b'>", "<p title=\"a'b\">", "<p title='a\\b'>", "<p title='a\nb'>",
]

# --------------------------------------------------------------------------
# Known gaps: the engine intentionally does not implement these yet, so the
# reference parser is expected to disagree. A known-gap sample that starts to
# match is reported as a note (the gap is closing), never as a failure.
# --------------------------------------------------------------------------

KNOWN_GAPS = [
    ("foreign content (SVG)", "<svg><circle cx=1/></svg>"),
    ("foreign content (SVG)", "<p><svg><foreignObject><div>x</div></foreignObject></svg></p>"),
    ("foreign content (MathML)", "<math><mi>x</mi></math>"),
    ("foreign content (MathML)", "<p><math><mtext><b>x</b></mtext></math></p>"),
    ("template insertion mode", "<template><tr><td>a</td></tr></template>"),
    ("template insertion mode", "<table><template><tr><td>a</td></tr></template></table>"),
]

# --------------------------------------------------------------------------
# Random corpus
# --------------------------------------------------------------------------

VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "keygen", "link", "meta",
        "param", "source", "track", "wbr"}

TABLE_TAGS = ["table", "tbody", "thead", "tfoot", "tr", "td", "th", "caption", "colgroup", "col"]
FORMAT_TAGS = ["a", "b", "i", "u", "s", "em", "strong", "nobr", "font", "big", "small", "tt", "code"]
BLOCK_TAGS = ["p", "div", "span", "ul", "ol", "li", "dl", "dt", "dd", "h1", "h2", "h3", "pre",
              "blockquote", "center", "address", "article", "section", "main", "header", "footer",
              "nav", "aside", "figure", "figcaption", "details", "summary", "dialog", "menu",
              "dir", "fieldset", "legend", "label", "form", "button", "marquee", "object", "applet",
              "listing", "output", "canvas"]
OTHER_TAGS = ["input", "textarea", "title", "style", "script",
              "xmp", "iframe", "noembed", "noframes", "noscript", "plaintext", "br", "img", "hr",
              "frameset", "frame", "body", "html", "head", "base", "link", "meta", "image", "wbr"]
TAGS = TABLE_TAGS * 4 + FORMAT_TAGS * 3 + BLOCK_TAGS * 2 + OTHER_TAGS

TEXTS = ["a", "b", "x", " ", "  ", "\n", "\t", "x y", "1", "é", "ا", "😀", "&amp;", "&lt;",
         "&#65;", "&#x80;", "&notit;", "&", "1<2", "a>b", "\"q\"", "'", "]]>", "<![CDATA[x]]>",
         "<?pi?>", "</", "<", "<!--", "-->", "<!x>", "</>", "<3", "\0", "\r\n", "\r"]
COMMENTS = ["", " c ", " a -- b ", "<!--", "-", ">", "&amp;", "x\0y"]
DOCTYPES = ["<!DOCTYPE html>", "<!doctype html PUBLIC \"x\" \"y\">", "<!DOCTYPE>",
            "<!doctype html SYSTEM \"about:legacy-compat\">", "<!doctype html bogus>"]
ATTRS = ["", "", "", " id=x", " class=\"a b\"", " type=hidden", " type=checkbox", " href='?a=1&b=2'",
         " disabled", " a=\"<b>&amp;\"", " data-x=1", " style=\"color:red\"", " lang=ar",
         " dir=rtl", " id", " id=", " a=b c=d", " A=B a=c"]
ODD = ["<", "</", "</>", "&", "<!x>", "</ >", "<3", "<a b='c'd=e>", "<a b= c>", "<a/b>",
       "<a b=\"c", "<!--", "-->", "<![CDATA[", "<?", "</a b>", "<a b=c/>", "<br/>"]


def generate(rng: random.Random) -> str:
    """Random document: a token soup with a bias towards balanced nesting."""
    parts: list[str] = []
    open_tags: list[str] = []
    if rng.random() < 0.15:
        parts.append(rng.choice(DOCTYPES))
    for _ in range(rng.randint(1, 40)):
        roll = rng.random()
        if roll < 0.30 and open_tags:
            if rng.random() < 0.85:
                tag = open_tags.pop()
            else:  # misnested end tag
                tag = rng.choice(open_tags)
                open_tags.remove(tag)
            parts.append(f"</{tag}>")
        elif roll < 0.62:
            tag = rng.choice(TAGS)
            attrs = rng.choice(ATTRS)
            self_closing = tag in VOID or rng.random() < 0.05
            parts.append(f"<{tag}{attrs}{'/' if self_closing else ''}>")
            if not self_closing:
                open_tags.append(tag)
        elif roll < 0.85:
            parts.append(rng.choice(TEXTS))
        elif roll < 0.92:
            parts.append(f"<!--{rng.choice(COMMENTS)}-->")
        elif roll < 0.94:
            parts.append(rng.choice(DOCTYPES))
        else:
            parts.append(rng.choice(ODD))
    if rng.random() < 0.7:
        while open_tags:
            parts.append(f"</{open_tags.pop()}>")
    return "".join(parts)


SECTION_END_TAG = re.compile(r"</(?:tbody|tfoot|thead)\s*>", re.IGNORECASE)


def classify(sample: str) -> str:
    """compared | known-gap | reference-deviation"""
    lowered = sample.lower()
    if "<template" in lowered or "</template" in lowered:
        return "known-gap"
    if "<svg" in lowered or "<math" in lowered:
        return "known-gap"
    if "<select" in lowered or "</select" in lowered:
        return "reference-deviation"
    if "<plaintext" in lowered:
        # parse5 still switches to the "text" insertion mode for <plaintext> and
        # reconstructs the formatting elements before inserting it; the current
        # standard (and Chromium) keep the insertion mode and reconstruct while
        # processing the following character tokens.
        return "reference-deviation"
    return "compared"


# --------------------------------------------------------------------------
# Dumpers
# --------------------------------------------------------------------------


def build_engine_dump() -> Path:
    """Builds engine_html_dump through UBuild (the repository's only build system)."""
    command = [sys.executable, str(ROOT / "tools" / "uboot" / "uboot.py"), "build", "engine_html_dump"]
    done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
    if done.returncode != 0 or not ENGINE_DUMP.exists():
        sys.stderr.write(done.stdout + done.stderr)
        raise SystemExit("difftest_html: UBuild could not build engine_html_dump")
    return ENGINE_DUMP


def dump_reference(samples: list[str], parse5_dir: Path) -> list[str]:
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as handle:
        json.dump(samples, handle)
        path = handle.name
    try:
        env = dict(os.environ, NODE_PATH=str(parse5_dir))
        done = subprocess.run(["node", str(DUMPER_JS), path], capture_output=True, text=True, env=env)
        if done.returncode != 0:
            sys.stderr.write(done.stderr)
            raise SystemExit("difftest_html: the reference dumper failed")
        return done.stdout.split("\n")[:-1]
    finally:
        os.unlink(path)


def dump_engine(samples: list[str], binary: Path) -> tuple[list[str | None], list[str]]:
    """Returns one dump per sample (None when the dumper crashed) and crash notes."""
    dumps: list[str | None] = []
    notes: list[str] = []
    with tempfile.NamedTemporaryFile("wb", suffix=".bin", delete=False) as handle:
        for sample in samples:
            raw = sample.encode("utf-8", "surrogatepass")
            handle.write(struct.pack("<I", len(raw)))
            handle.write(raw)
        path = handle.name
    try:
        done = subprocess.run([str(binary), "--batch", path], capture_output=True, text=True, timeout=120)
    finally:
        os.unlink(path)
    if done.returncode == 0:
        lines = done.stdout.split("\n")[:-1]
        if len(lines) == len(samples):
            return list(lines), notes
        notes.append(f"dumper printed {len(lines)} lines for {len(samples)} samples")
        return [None] * len(samples), notes
    # A crash or a timeout: find the offending sample by bisection.
    notes.append(f"dumper exited with status {done.returncode} ({done.stderr.strip()[:200]})")
    if len(samples) == 1:
        return [None], notes
    middle = len(samples) // 2
    left, left_notes = dump_engine(samples[:middle], binary)
    right, right_notes = dump_engine(samples[middle:], binary)
    return left + right, notes + left_notes + right_notes


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--parse5", default=os.environ.get("ULTRA_DIFFTEST_PARSE5", "/tmp/oracle8/node_modules"),
                        help="directory that contains the parse5 package, version 8 or newer "
                             "(default: %(default)s)")
    parser.add_argument("--engine-dump", help="use this html_dump binary instead of building it")
    parser.add_argument("--samples", type=int, default=3000, help="number of random samples (default: %(default)s)")
    parser.add_argument("--seed", type=int, default=1, help="random seed (default: %(default)s)")
    parser.add_argument("--corpus-only", action="store_true", help="run only the fixed corpus and known gaps")
    parser.add_argument("--max-report", type=int, default=15, help="mismatches to print (default: %(default)s)")
    parser.add_argument("--show-skipped", action="store_true",
                        help="list the samples that were not compared")
    parser.add_argument("--report", help="write the full result as JSON to this path")
    args = parser.parse_args()

    parse5_dir = Path(args.parse5).resolve()
    if not (parse5_dir / "parse5").exists():
        print(f"difftest_html: parse5 not found in {parse5_dir} "
              "(npm install --prefix /tmp/oracle8 parse5@8)", file=sys.stderr)
        return 2
    binary = Path(args.engine_dump).resolve() if args.engine_dump else build_engine_dump()

    samples = list(FIXED)
    kinds = ["fixed"] * len(FIXED)
    rng = random.Random(args.seed)
    if not args.corpus_only:
        for _ in range(args.samples):
            samples.append(generate(rng))
            kinds.append("random")
    gap_start = len(samples)
    for _, sample in KNOWN_GAPS:
        samples.append(sample)
        kinds.append("known-gap")

    reference = dump_reference(samples, parse5_dir)
    engine, crash_notes = dump_engine(samples, binary)
    if len(reference) != len(samples):
        print(f"difftest_html: reference dumper returned {len(reference)} lines for {len(samples)} samples",
              file=sys.stderr)
        return 2

    mismatches: list[dict[str, object]] = []
    attributed: list[dict[str, object]] = []
    skipped = {"known-gap": 0, "reference-deviation": 0}
    gap_matches: list[int] = []
    compared = 0
    for index, sample in enumerate(samples):
        category = classify(sample)
        if category != "compared":
            skipped[category] += 1
            if engine[index] == reference[index]:
                gap_matches.append(index)
            continue
        compared += 1
        if engine[index] == reference[index]:
            continue
        entry = {
            "index": index,
            "kind": kinds[index],
            "sample": sample,
            "ultra": engine[index],
            "reference": reference[index],
        }
        reduced = SECTION_END_TAG.sub("", sample)
        if reduced != sample:
            reduced_engine, _ = dump_engine([reduced], binary)
            reduced_reference = dump_reference([reduced], parse5_dir)
            if reduced_engine[0] == reduced_reference[0]:
                attributed.append(entry)
                continue
        mismatches.append(entry)

    fixed_count = kinds.count("fixed")
    random_count = kinds.count("random")
    print(f"difftest_html: fixed={fixed_count} random={random_count} compared={compared} "
          f"skipped_known_gap={skipped['known-gap']} "
          f"skipped_reference_deviation={skipped['reference-deviation']}")
    print(f"difftest_html: mismatches={len(mismatches)} "
          f"attributed_reference_deviations={len(attributed)} "
          f"crashes={sum(1 for dump in engine if dump is None)}")
    for note in crash_notes:
        print(f"difftest_html: note: {note}")
    for entry in attributed[: args.max_report]:
        print(f"--- attributed deviation #{entry['index']} ({entry['kind']}): "
              "parse5 legacy in-row section end tag")
        print(f"  sample:    {entry['sample']!r}")
        print(f"  ultra:     {entry['ultra']}")
        print(f"  reference: {entry['reference']}")
    if len(attributed) > args.max_report:
        print(f"... {len(attributed) - args.max_report} more attributed deviation(s)")
    for index in gap_matches:
        print(f"difftest_html: note: skipped sample now matches the reference: {samples[index]!r}")
    if args.show_skipped:
        for index, sample in enumerate(samples):
            if classify(sample) != "compared":
                print(f"  skipped ({classify(sample)}): {sample!r}")
    for mismatch in mismatches[: args.max_report]:
        print(f"--- mismatch #{mismatch['index']} ({mismatch['kind']})")
        print(f"  sample:    {mismatch['sample']!r}")
        print(f"  ultra:     {mismatch['ultra']}")
        print(f"  reference: {mismatch['reference']}")
    if len(mismatches) > args.max_report:
        print(f"... {len(mismatches) - args.max_report} more mismatch(es); use --max-report or --report")

    if args.report:
        Path(args.report).write_text(json.dumps({
            "seed": args.seed,
            "fixed": fixed_count,
            "random": random_count,
            "compared": compared,
            "skipped": skipped,
            "known_gaps": [{"reason": reason, "sample": sample} for reason, sample in KNOWN_GAPS],
            "mismatches": mismatches,
            "attributed_reference_deviations": attributed,
            "crash_notes": crash_notes,
        }, ensure_ascii=False, indent=2), encoding="utf-8")
    return 1 if mismatches or any(dump is None for dump in engine) else 0


if __name__ == "__main__":
    sys.exit(main())
