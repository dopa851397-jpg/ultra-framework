#!/usr/bin/env python3
"""Differential test of the Ultra HTML parser against a reference parser.

Development-only tool. The reference parser (parse5, an npm package) is NOT a
dependency of Ultra and is never linked into the product: it is used here only
to cross-check tree construction while the engine is being written. The engine
side is always the repository's own parser, built through UBuild.

    npm install --prefix /tmp/oracle8 parse5@8
    python3 tools/engine/difftest_html.py --parse5 /tmp/oracle8/node_modules
    python3 tools/engine/difftest_html.py --samples 20000 --seed 7
    python3 tools/engine/difftest_html.py --no-fragments --corpus-only

The tool exits with status 1 when a compared sample parses differently, or when
the engine dumper crashes on a sample.

Every sample is compared in several modes:

* ``document``: the sample is parsed as a complete document;
* ``document-noscript``: the same, with scripting disabled (``<noscript>`` is
  parsed as markup instead of raw text);
* ``fragment:<context>``: the sample is parsed as an HTML fragment with the
  given context element (an HTML tag, or ``svg:tag`` / ``math:tag``).

Samples are grouped as follows:

* compared: the dumps of both parsers must be identical;
* reference deviation (by sample text): parse5 still implements the "in select"
  and "in select in table" insertion modes, which the current HTML Standard and
  Chromium no longer have (select handling moved into "in body"), and it still
  switches to the "text" insertion mode for <plaintext>. Those samples are
  skipped and covered by unit tests derived from the standard instead;
* reference deviation (attributed): a mismatch is attributed to a known parse5
  deviation when both parsers agree on a reduced sample that removes the
  construct in question:
  - ``</tbody>``, ``</tfoot>`` or ``</thead>`` end tags: parse5 pops the row
    when *any* row is in table scope; the standard (and Chromium) require an
    element with the same tag name as the token to be in table scope;
  - <form> inside template contents: parse5 implements the older rule ("if
    there is a template element on the stack of open elements"); the standard
    now says "if the parser is not parsing template contents", which also
    covers a template fragment context element;
  - ``<![CDATA[`` in fragment parsing with a foreign context element: parse5's
    fragment parser never recognizes CDATA sections; the standard uses the
    adjusted current node, which is the fragment context element;
  - two consecutive NUL characters in fragment parsing with a foreign context
    element: parse5's fragment parser emits a single U+FFFD; the standard
    replaces every NUL character token with its own U+FFFD;
  - block-level start tags (the "address, article, aside, ..., ul" list of the
    "in body" mode) followed by ``<frameset>``: parse5 sets the frameset-ok
    flag to "not ok" for them; the standard does not, so it still replaces the
    body element with the frameset;
  - table structure tags (caption, col, colgroup, table, tbody, tfoot, thead,
    td, th, tr) after a ``<template>`` start tag: parse5's table scope only
    stops at html and table; the standard (and Chromium) also stop at template.
  When a sample needs several reductions to agree, the reasons are combined.
  Attributed samples are listed, not counted as failures.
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
    "", "hi", "<p>hi", "  \n <html lang=ar dir=rtl>", "<html>", "<html><body>", "<html><head><body>",
    "<head>", "<body>", "<html><head></head><body>", "<html></html>", "<head></head><body></body>",
    "<!doctype html><html><head><title>x</title></head><body><p>hi</p></body></html>",
    "<!doctype html><p>ok", "<!-- c --><html><!-- in head --><body><!-- in body -->",
    "<html><head><!-- h --></head><body><!-- b --></body>", "<html><!--x-->",
    "<html><head></head><!--x--><body></body>", "<body><!--x--></body>",
    "<head><meta charset=utf-8><link rel=stylesheet href=a.css></head>",
    "<head><title></title><base href=/></head>",
    "<head><meta><title>a</title><style>b</style><script>c</script></head>", "<body>a</body>b",
    "<body><p>a</body>b", "<body>a</body><!-- c -->", "<body>a</body></html><!-- d -->",
    "<body>a</body><p>b", "<body>a</body><html lang=x>", "<body>a</body></html><p>b",
    "<body>a</body></body>", "<body></body></html>x",
    "<!doctype html><html><head></head><body></body></html><!--x-->", "<body><body class=x>",
    "<html lang=en><html dir=rtl>", "<title>a</title><body>b", "<body><title>a</title>b",
    "<body><style>a</style>", "<body><script>a</script>", "<body><link rel=x><meta><base>",
    "<body><noframes>a</noframes>", "<head><noframes>a</noframes>", "<head><noscript><link></noscript>",
    "<frameset><frame src=a></frameset>", "<frameset><frame></frameset><noframes>x</noframes>",
    "<body><frameset>", "<p><frameset>", "<frameset></frameset><p>x", "<body>a</body><frameset>",
    "<frameset><frame></frameset><p>a", "<frameset><frame></frameset></frameset>",
    "<frameset></frameset></html>x", "<frameset><frame></frameset><body>",
    "<frameset><noframes>a</noframes></frameset>",
    "<frameset><frame><frameset><frame></frameset></frameset>", "<frameset><frame></frameset><!--c-->",
    "<frameset><frame></frameset></html><!--c-->", "<frameset><frame></frameset></html><p>x",
    "<html><frameset><frame></frameset></html>", "<p>a<frameset><frame></frameset>", "<br><img src=a>",
    "a</br>b", "<image src=a>", "<p>a<p>b", "<div><p>a</div>b", "<ul><li>a<li>b</ul>",
    "<ul><li>a<ul><li>b</ul><li>c</ul>", "<dl><dt>a<dd>b<dt>c</dl>", "<h1>a<h2>b</h2>", "<body></p>",
    "<p>a</p></p>", "<a href=x>1<a href=y>2", "<button>a<button>b", "<pre>\nhi</pre>",
    "<textarea>\n<b>&amp;</textarea>", "<p ID=A id=b class='x y' data-x=1>", "<DIV><SPAN>x</SPAN></DIV>",
    "<p>a<div>b</div>c", "<p><div>b", "<li>a<li>b", "<dt>a<dd>b", "<form><form>", "<form><div><form>",
    "<nobr>a<nobr>b", "<applet><b>x</applet>y", "<marquee><p>x</marquee>", "<object><p>x</object>",
    "<p><button><button>", "<hr>", "<p>a<hr>b", "<input type=hidden><input>", "<keygen>", "<wbr>",
    "<embed>", "<area>", "<param>", "<source>", "<track>", "<bgsound>", "<basefont>", "<menu><li>a",
    "<dir><li>a", "<center>a", "<address>a", "<article><section>a", "<details><summary>a", "<dialog>a",
    "<figure><figcaption>a", "<hgroup><h1>a<h2>b", "<search>a", "<listing>\nx</listing>", "<xmp><b></xmp>",
    "<iframe><b></iframe>", "<noembed><b></noembed>", "<noscript><b></noscript>", "<plaintext><b>&amp;",
    "<pre><plaintext><b>x", "<p>a<plaintext>b", "<h1>a</h2>b", "<h1><h2>a</h1>b", "<p>a</div>b",
    "<div>a</p>b", "<span>a</span></span>", "<b>a</b></b>", "<li>a</li></li>", "<table></table>x",
    "<p>a<b>b<i>c</p>d</i>e", "<style>a < b & c</style>",
    "<script>if (a<b) x=\"</scr\"+\"ipt>\";</script>", "<script><!--<script></script>--></script>",
    "<body><script>var s = '<b>';</script>", "<p>a<noscript><b></noscript>", "<script>a</script >",
    "<script>a</scriptx>", "<script>a</scri</script>", "<style>a</st", "<textarea>a</textare",
    "<title>a</tit", "<script>", "<style>", "<textarea>", "<title>", "<script></script></script>",
    "<script><!--</script>", "<script><!--<script>--></script>", "<script>\"</script>\"</script>",
    "<script>var a = 1 < 2 && 3 > 2;</script>", "<style>/* </styl> */</style>",
    "<textarea></textarea></textarea>", "<p><b>bold <i>both</b> italic</i></p>",
    "<p><b>bold</p><p>still bold</p>", "<b><p>x</b>y</p>", "<b class=x><p>y</b>z</p>", "<b>1<i>2</b>3</i>",
    "<a>1<p>2<a>3</a>4</p>5</a>", "<table><b>x</b></table>", "<table>a</table>", "<b><i><a><s><tt><p>x",
    "<font color=red><p>x</font>y", "<a><b><a>", "<b><p></b></p>", "<a><div></a></div>",
    "<b>1<p>2</b>3</p>4", "<a>1<div>2</a>3</div>4", "<p><b>1<i>2</b>3</i>4</p>",
    "<b><p><i><a><s><tt><div>x", "<a><p></a></p>", "<b><b><b><b><b><b><b><b><b><b><p>x</b>",
    "<a>1<b>2<a>3</a>4</b>5</a>", "<nobr>a<nobr>b<nobr>c", "<p><nobr>1<nobr>2</nobr>3",
    "<i><p>a</i>b</p>c", "<b><table><tr><td>x</td></tr></table></b>", "<b><table>x</table>y</b>",
    "<a><b><i><u><s><p>x</a>y</b>z</i>w</u>v</s>u", "<table><tr><td>a<td>b</table>",
    "<table><thead><tr><th>h</th></tr></thead><tbody><tr><td>d</td></tr></tbody></table>",
    "<table><caption>c</caption><colgroup><col><col></colgroup></table>",
    "<table><tr><td>a</td></tr><tr><td>b</td></tr></table>", "<table><td>a</table>",
    "<table><p>x</p></table>", "<table><tr><td><select><option>x</select></td></tr></table>", "<table>",
    "</table>", "<table></table></table>", "<table><table>", "<table><tr>", "<table><tr></tr>",
    "<table><tr></tr></table>", "<table><td>", "<table><td></td>", "<table><th>a<th>b",
    "<table><tr><td>a<tr><td>b", "<table><tr><td>a</td><td>b</tr><tr><td>c",
    "<table><tbody><tr><td>a</table>", "<table><tbody><tbody>", "<table><thead><tbody><tfoot>",
    "<table><tfoot><tr><td>a", "<table><col>", "<table><col><col>", "<table><colgroup>",
    "<table><colgroup><col></colgroup><col>", "<table><colgroup></colgroup>",
    "<table><colgroup>a</colgroup>", "<table><colgroup><tr>", "<table><caption>", "<table><caption>a",
    "<table><caption><table>", "<table><caption><tr>", "<table><caption></caption>",
    "<table><caption></caption><tr><td>a", "<table><tr><td><caption>", "<table><tr><td></td><td>",
    "<table><tr><td></th>", "<table><tr></td>", "<table><tr><td>a</tr></table>",
    "<table><tr><td>a</table>", "<table><tr><td>a</tbody>", "<table><tr><td>a</thead>",
    "<table><tbody><tr><td>a</td></tr></tbody><tr>", "<table><tbody></tbody>", "<table><tbody></table>",
    "<table><tbody><td>a", "<table><tbody><tr><th>a<tbody><tr><th>b", "<table><tr><td><table><tr><td>b",
    "<table><tr><td><table></table>", "<table><tr><td>a</td><table>", "<table><tr><table>",
    "<table><tr><td><tr>", "<table><tr><td><td>", "<table><tr><td><th>", "<table><tr><td><tbody>",
    "<table><tr><td><colgroup>", "<table><tr><td><col>", "<table>a<tr><td>b", "<table> a <tr><td>b",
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
    "<table><tr><td><table><caption>x</caption></table>", "<table><tr><td>a</td></tr></table></table>",
    "<table><tr><td>a</td></tr></table><table><tr><td>b",
    "<table><tbody><tr><td>a</td></tr><tfoot><tr><td>b", "<table><tr><td>a<td>b<tr><td>c<td>d",
    "<table><tr><th>a<td>b<th>c", "<table><tr><td>a</th><td>b", "<table><td><td>",
    "<table><tr><td><select></td>", "<table><tr><td><select><option>a</select><option>b",
    "<table><select><option>a</select>", "<table><tr><select><option>a</select><td>b",
    "<table><tr><td>a<select><option>b</select></td></tr></table>", "<table><tr><td><select><table>",
    "<table><tr><td><select></table>", "<table><tr><td><select><td>", "<table><tr><td><select></td>x",
    "<table><tr><td><select></tr></table>", "<table><caption><table><tr><td>a",
    "<table><caption>a<tbody><tr><td>b", "<table><colgroup><col><tr><td>a",
    "<table><colgroup></colgroup><tr><td>a", "<table><tbody><tr><td>a</td><td>b</tbody><tr>",
    "<table><tr><td>a</td></tr></tbody></table>", "<table><tr><td>a</td></tr></thead>",
    "<table><tr><td>a</td></tr></tfoot>", "<table><tr><td>a</td></tr></caption>",
    "<table><tr><td>a</td></tr></colgroup>", "<table><tr><td>a</td></tr></col>",
    "<table><tr><td>a</td></tr></body>", "<table><tr><td>a</td></tr></html>",
    "<table><tr><td>a</td></tr><template>", "<table><tr><td> </td><td>\n</td></tr></table>",
    "<table> <tbody> <tr> <td> a </td> </tr> </tbody> </table>", "<select><option>a<option>b</select>",
    "<select><option>a<optgroup><option>b</select>", "<select><table>", "<select><table><tr><td>a",
    "<select><tr>", "<select></table>", "<select><option><table>", "<select><input>", "<select><textarea>",
    "<select><select>", "<select><optgroup><option>a<optgroup><option>b", "<select><option>a</optgroup>",
    "<select><hr><option>a", "<select><optgroup><hr>", "<select><option>a<optgroup>b</optgroup>c",
    "<select>a</select>b", "<select></select></select>", "<select><option>a</option></option>",
    "<select><b>x</b>", "<select><div>x</div>", "<select><script>a</script>", "<select><style>a</style>",
    "<select><!--c-->", "<select>\n a \n", "<select><option>a<optgroup></option>b", "<select><caption>",
    "<select><td>", "<select><tbody>", "<select><colgroup>", "<select><col>", "<select><th>",
    "<select><thead>", "<select><tfoot>", "<select></body>", "<select></html>", "<select></tr>",
    "<select></td>", "<select></caption>", "<select></tbody>", "a<b>c", "a<b", "a<1b>", "<!-->", "<!--->",
    "<!-- a -- b -->", "<!-- a --!>", "<!-- <!-->", "<!-- x", "<?pi?>", "</ >", "<!bogus>",
    "<![CDATA[x]]>", "<!doctype>", "<!doctype html bogus>",
    "<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01//EN\" \"http://x\">",
    "<!DOCTYPE html SYSTEM 'about:legacy-compat'>", "&amp;&lt;&gt;&quot;&apos;", "&notit;", "&noti",
    "&NotEqualTilde;", "&unknown;", "&#0;&#xD800;&#x110000;&#x80;&#129;&#x9F;", "&#65;&#x42;", "&amp",
    "&ampx", "a & b", "<a href='?a=1&amp=2'>", "<a href='?a=1&amp;'>", "<a title='&noti'>",
    "<a title='&amp'>", "<a href=x HREF=y>", "<a href=\"x\"y>", "<a b = c >", "<a href=/foo>", "<br/>",
    "<a b/>", "<a b=c/>", "<a b='c'd=e>", "<a b= c>", "<a/b>", "<a b=\"c", "<a b='c", "<a b=c", "</a b>",
    "</a/>", "<A HREF=X>", "<p\n\tid\n=\nx\n>", "<p id = 'x' >", "<p id>", "<p id=>", "<p =x>",
    "<p id=\"\">", "<p id=''>", "<p id=\"a\" id=\"b\">", "<p a=1 a=2 a=3>", "<p a=1 b=2 a=3>",
    "<p>éا😀</p>", "<p>\u0000</p>", "<a b=\u0000>", "<!--\u0000-->", "<!DOCTYPE \u0000>",
    "<p title='\u0000'>", "<script>\u0000</script>", "<style>\u0000</style>",
    "<textarea>\u0000</textarea>", "<title>\u0000</title>", "<xmp>\u0000</xmp>", "<plaintext>\u0000",
    "<p>a\r\nb\rc\nd</p>", "<pre>\r\nx</pre>", "<pre>\nx</pre>", "<pre>\n\nx</pre>",
    "<textarea>\n\nx</textarea>", "<pre><pre>\nx</pre></pre>", "<p>\n", " \n\t<p>", "<body> \n </body>",
    "<html> \n </html>", "<head> \n </head>", "<p title=\"a&quot;b&amp;c\">x &lt; y &nbsp; z</p><br>",
    "<p title='a\"b'>", "<p title=\"a'b\">", "<p title='a\\b'>", "<p title='a\nb'>",
]

# --------------------------------------------------------------------------
# Template contents and foreign content (SVG / MathML): every rule of the
# "in template" mode, the tree construction dispatcher, the integration
# points, the breakout list, the attribute / tag name adjustments and the
# foreign end tag loop.
# --------------------------------------------------------------------------

FOREIGN_TEMPLATE = [
    # comments and text inserted while a table mode runs directly inside a template
    "<template><!--c--></template>", "<template><tr><!--c--></tr></template>",
    "<template><table><!--c--></table></template>", "<template><tr>x</tr><!--c--><tr>y</tr></template>",
    "<template><tbody><!--c--></tbody></template>", "<template><caption><!--c--></caption></template>",
    "<template><colgroup><!--c--></colgroup></template>", "<template><td><!--c--></td></template>",
    "<template><table><tr><td><!--c--></td></tr></table></template>",
    "<template><table><tr><td><table><!--c--></table></td></tr></table></template>",
    "<template><tr><td>x</td></tr><!--c--></template>", "<template><tr><?pi?></tr></template>",
    "<template><table><tr><td>x</td></tr></table><?pi?></template>",
    "<svg><circle cx=1 /></svg>", "<p><svg><foreignObject><div>x</div></foreignObject></svg></p>",
    "<math><mi>x</mi></math>", "<p><math><mtext><b>x</b></mtext></math></p>",
    "<template><tr><td>a</td></tr></template>", "<table><template><tr><td>a</td></tr></template></table>",
    "<svg><desc><p>x</p></desc></svg>", "<svg><title><p>x</p></title></svg>",
    "<math><annotation-xml encoding=\"text/html\"><p>x</p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"application/xhtml+xml\"><p>x</p></annotation-xml></math>",
    "<math><annotation-xml><svg><circle/></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><circle/></svg></annotation-xml></math>",
    "<math><mi><mglyph></mglyph></mi></math>", "<math><mi><malignmark></malignmark></mi></math>",
    "<math><mi><b>x</b></mi></math>", "<math><mi><p>x</p></mi></math>", "<svg><p>x</p></svg>",
    "<svg><b>x</b></svg>", "<svg><font color=red>x</font></svg>", "<svg><font>x</font></svg>",
    "<svg><br></svg>", "<svg><p></svg>", "<svg><g><p>x</g></svg>",
    "<svg><foreignObject><p></foreignObject></svg>",
    "<svg><foreignObject><svg><circle/></svg></foreignObject></svg>",
    "<svg><foreignObject><math><mi>x</mi></math></foreignObject></svg>", "<svg><script>x</script></svg>",
    "<svg><script/>x</svg>", "<svg><SCRIPT>x</SCRIPT></svg>",
    "<svg><clippath><altglyph></altglyph></clippath></svg>",
    "<svg><textpath xlink:href=\"#a\" xml:lang=\"en\" xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" viewbox=\"0 0 1 1\" preserveaspectratio=\"x\"></textpath></svg>",
    "<math><mi definitionurl=\"x\" xlink:href=\"#a\" xml:space=\"preserve\"></mi></math>",
    "<svg><a xlink:href=x><circle/></a></svg>", "<svg></svg>x", "<svg/>x", "<math/>x",
    "<svg><circle/></svg><p>y", "<p><svg><p>x</svg>y", "<b><svg><b>x</b></svg>",
    "<table><svg><g><tr><td>x</td></tr></g></svg></table>",
    "<table><tr><td><svg><g>x</g></svg></td></tr></table>",
    "<svg><g><table><tr><td>x</td></tr></table></g></svg>", "<svg><tr><td>x</td></tr></svg>",
    "<template><svg><circle/></svg></template>", "<template><math><mi>x</mi></math></template>",
    "<template><template><p>x</p></template></template>", "<template><p>x</p></template><p>y</p>",
    "<template><p>x</template>y", "<template><table><tr><td>x</td></tr></table></template>",
    "<template><td>x</td>", "<template><caption>x</caption></template>", "<template><col></template>",
    "<template><colgroup><col></colgroup></template>",
    "<template><tbody><tr><td>x</td></tr></tbody></template>",
    "<template><thead><tr><th>x</th></tr></thead></template>", "<template><script>x</script></template>",
    "<template><style>x</style></template>", "<template><title>x</title></template>",
    "<template><base href=x><link rel=y></template>", "<template><head></head></template>",
    "<template><body></body></template>", "<template><html></html></template>",
    "<template><frameset></frameset></template>", "<template><form></form></template>",
    "<template><form><form></form></template>", "<template></form></template>",
    "<template><p><form></form></template>", "<template><b><p>x</b>y</p></template>",
    "<template><a><p>x</a></p></template>", "<template><table><form></form></table></template>",
    "<template><table><tr><td>x</td></tr></table><p>y</p></template>",
    "<template><select><option>x</select></template>", "<template><ul><li>x</ul></template>",
    "<template><h1>x</h1></template>", "<template><div></div></template>", "<template><!--c--></template>",
    "<template>\n x \n</template>", "<template> </template>", "<template></template>", "<template>",
    "<template><p>", "<template><tr>", "<template><td>", "<template><table>", "<template><table><tr>",
    "<template><table><td>", "<template><table><caption>", "<template><table><colgroup>",
    "<template><table><tbody>", "<template><table><tr><td>", "<template></table>", "<template></tr>",
    "<template></td>", "<template></tbody>", "<template></caption>", "<template></colgroup>",
    "<template></col>", "<template></p>", "<template></div>", "<template></b>", "<template></select>",
    "<template></script>", "<template></style>", "<template></title>", "<template></head>",
    "<template></body>", "<template></html>",
    "<table><tr><td><template><td>x</td></template></td></tr></table>",
    "<table><tr><template><td>x</td></template></tr></table>",
    "<table><template><td>x</td></template></table>",
    "<table><template><caption>x</caption></template></table>",
    "<table><template><col></template></table>",
    "<table><template><tbody><tr><td>x</td></tr></tbody></template></table>",
    "<table><template></template><tr><td>x</td></tr></table>",
    "<table><tr><td><template></template></td></tr></table>",
    "<table><tr><td><template><template>x</template></template></td></tr></table>",
    "<select><template><option>x</option></template></select>", "<select><template></template></select>",
    "<p><template><p>x</p></template></p>", "<div><template></div></template>",
    "<template><b>x</template>y", "<b><template>x</template></b>",
    "<body><template><body>x</body></template>", "<head><template><head></head></template>",
    "<table><tr><td>a</td></tr><template>", "<table><tr><td>a</td></tr></template><p>x",
    "<svg><foreignObject><template><p>x</p></template></foreignObject></svg>",
    "<math><mtext><template><p>x</p></template></mtext></math>",
    "<template><svg><foreignObject><template>x</template></foreignObject></svg></template>",
    "<svg><math><mi>x</mi></math></svg>", "<math><svg><circle/></svg></math>",
    "<math><mi><svg><circle/></svg></mi></math>", "<math><mtext><svg><circle/></svg></mtext></math>",
    "<svg><foreignObject><math><mtext><svg><circle/></svg></mtext></math></foreignObject></svg>",
    "<svg><desc><math><mi>x</mi></math></desc></svg>", "<svg><title><b>x</b></title></svg>",
    "<svg><g><title><b>x</b></title></g></svg>", "<svg><g><desc>x</desc></g></svg>",
    "<svg><g><desc><p>x</p></desc></g></svg>", "<svg><svg><circle/></svg></svg>",
    "<svg><math><mi><mglyph></mglyph></mi></math></svg>", "<math><mtext><mglyph></mglyph></mtext></math>",
    "<math><mtext><malignmark></malignmark></mtext></math>", "<math><mi><mi>x</mi></mi></math>",
    "<math><mo><mi>x</mi></mo></math>", "<math><mn><ms>x</ms></mn></math>",
    "<math><annotation-xml encoding=\"TEXT/HTML\"><p>x</p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"application/XHTML+XML\"><p>x</p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/xml\"><p>x</p></annotation-xml></math>",
    "<math><annotation-xml><p>x</p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><mglyph></mglyph></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><b><mglyph></mglyph></b></annotation-xml></math>",
    "<math><mi>a</mi><mo>b</mo></math>", "<math><mi><b><i>x</b></i></mi></math>",
    "<math><mi><b><p>x</b>y</p></mi></math>", "<math><mi><table><tr><td>x</td></tr></table></mi></math>",
    "<math><mi><select><option>x</select></mi></math>", "<math><mi><li>x</li></mi></math>",
    "<math><mi><a>x</a></mi></math>", "<math><mi><form></form></mi></math>",
    "<math><mi><dd>x</dd></mi></math>", "<math><mi><h1>x</h1></mi></math>",
    "<math><mi><button>x</button></mi></math>", "<math><mi><nobr>x</nobr></mi></math>",
    "<math><mi><applet>x</applet></mi></math>", "<math><mi><caption>x</caption></mi></math>",
    "<math><mi><td>x</td></mi></math>", "<math><mi><svg><p>x</p></svg></mi></math>",
    "<svg><g><li>x</li></g></svg>", "<svg><g><h1>x</h1></g></svg>", "<svg><g><a>x</a></g></svg>",
    "<svg><g><font>x</font></g></svg>", "<svg><g><font size=1>x</font></g></svg>",
    "<svg><g><font face=x>y</font></g></svg>", "<svg><g><hr></g></svg>", "<svg><g><img src=x></g></svg>",
    "<svg><g><meta></g></svg>", "<svg><g><embed></g></svg>", "<svg><g><table></table></g></svg>",
    "<svg><g><ruby></ruby></g></svg>", "<svg><g><var></var></g></svg>",
    "<svg><g><sub></sub><sup></sup></g></svg>", "<svg><g><listing></listing><menu></menu></g></svg>",
    "<svg><g><nobr></nobr></g></svg>",
    "<svg><g><code></code><center></center><strike></strike><tt></tt><u></u><s></s><small></small><big></big><strong></strong><em></em><dd></dd><dl></dl><dt></dt><div></div><span></span><blockquote></blockquote><body></body><br></br><head></head><i></i><ol></ol><p></p><pre></pre><ul></ul></g></svg>",
    "<svg><g></br></g></svg>", "<svg><g></p></g></svg>", "<svg><g></div></g></svg>",
    "<svg><g></svg></g></svg>", "<svg><g></b></g></svg>", "<svg><g></mi></g></svg>",
    "<svg><g></circle></g></svg>", "<svg><g><circle></circle></g></svg>",
    "<svg><g><circle/></circle></g></svg>", "<svg><g><circle><rect/></circle></g></svg>",
    "<svg><a><b></a></b></svg>", "<svg><g><b><i></b></i></g></svg>", "<svg><g>x</g></svg>",
    "<svg>\n x \n</svg>", "<svg><g> </g></svg>", "<svg><!--c--></svg>",
    "<!doctype html><svg><g></g></svg>", "<svg><g><!doctype html></g></svg>",
    "<svg><g><![CDATA[x]]></g></svg>", "<svg><g>&amp;</g></svg>", "<svg><g>\u0000</g></svg>",
    "<math><mi>\u0000</mi></math>", "<math><mtext>\u0000</mtext></math>",
    "<svg><foreignObject>\u0000</foreignObject></svg>",
    "<math><annotation-xml encoding=\"text/html\">\u0000</annotation-xml></math>",
    "<svg><g>\u0000</g></svg>", "<svg><g><p>x</p><p>y</p></g></svg>",
    "<svg><g><p><svg><g><p>x</g></svg></p></g></svg>",
    "<svg><foreignObject><p><svg><foreignObject><p>x</p></foreignObject></svg></p></foreignObject></svg>",
    "<math><mi><math><mi>x</mi></math></mi></math>",
    "<math><mtext><math><mtext>x</mtext></math></mtext></math>",
    "<math><mi><math><mi><b>x</b></mi></math></mi></math>",
    "<svg><foreignObject><svg><foreignObject><p>x</p></foreignObject></svg></foreignObject></svg>",
    "<svg><foreignObject><g><p>x</p></g></foreignObject></svg>",
    "<svg><foreignObject><g>x</g></foreignObject></svg>",
    "<svg><foreignObject><circle/></foreignObject></svg>",
    "<svg><foreignObject><desc><p>x</p></desc></foreignObject></svg>",
    "<svg><desc><desc><p>x</p></desc></desc></svg>", "<svg><title><title><p>x</p></title></title></svg>",
    "<math><annotation-xml encoding=\"text/html\"><annotation-xml encoding=\"text/html\"><p>x</p></annotation-xml></annotation-xml></math>",
    "<math><mi><annotation-xml encoding=\"text/html\"><p>x</p></annotation-xml></mi></math>",
    "<math><annotation-xml encoding=\"text/html\"><mi>x</mi></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><mi>x</mi></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><g><p>x</p></g></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><table><tr><td>x</td></tr></table></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><template><p>x</p></template></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><script>x</script></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><style>x</style></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><select><option>x</select></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><form></form></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><li>x</li></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><p></p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><p>x</p></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><font color=x>y</font></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><b><svg><b>x</b></svg></b></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><b><p>x</b>y</p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><a><p>x</a></p></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><title><p>x</p></title></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><g><title><p>x</p></title></g></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><svg><g><desc><p>x</p></desc></g></svg></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><mi><p>x</p></mi></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><mtext><p>x</p></mtext></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><mi><mglyph></mglyph></mi></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><mi><malignmark></malignmark></mi></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><annotation-xml><svg><circle/></svg></annotation-xml></math></annotation-xml></math>",
    "<math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><p>x</p></annotation-xml></math></annotation-xml></math>",
    "<svg><foreignObject><svg><g><title><b>x</b></title></g></svg></foreignObject></svg>",
    "<svg><foreignObject><math><mi><svg><title><b>x</b></title></svg></mi></math></foreignObject></svg>",
    "<svg><foreignObject><math><mtext><svg><desc><b>x</b></desc></svg></mtext></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml encoding=\"text/html\"><b>x</b></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml><svg><b>x</b></svg></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml><svg><circle/></svg></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml><b>x</b></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml encoding=\"text/html\"><svg><b>x</b></svg></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml encoding=\"text/html\"><mglyph></mglyph></annotation-xml></math></foreignObject></svg>",
    "<svg><foreignObject><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><mglyph></mglyph></annotation-xml></math></annotation-xml></math></foreignObject></svg>",
    "<svg><g><mglyph></mglyph></g></svg>", "<math><mi><mglyph><p>x</p></mglyph></mi></math>",
    "<math><mi><mglyph><b>x</b></mglyph></mi></math>",
    "<math><mi><mglyph><mglyph></mglyph></mglyph></mi></math>",
    "<math><mi><malignmark><p>x</p></malignmark></mi></math>",
    "<math><mi><mglyph><svg><circle/></svg></mglyph></mi></math>",
    "<math><mi><mglyph></mglyph><p>x</p></mi></math>", "<math><mi><p>x</p><mglyph></mglyph></mi></math>",
    "<math><mi><b><mglyph></mglyph></b></mi></math>", "<math><mi><mglyph></mi></math>",
    "<math><mi></mglyph></mi></math>", "<math><mi></mi></math>", "<math><mi><mi></mi></mi></math>",
    "<math><mtext></mtext></math>", "<math><mtext></mglyph></mtext></math>",
    "<math><mtext></malignmark></mtext></math>", "<math><mtext></b></mtext></math>",
    "<math><mtext></p></mtext></math>", "<math><mtext></svg></mtext></math>",
    "<math><mtext></math></mtext></math>", "<math><mtext></table></mtext></math>",
    "<math><mtext></template></mtext></math>", "<math><mtext></form></mtext></math>",
    "<math><mtext></li></mtext></math>", "<math><mtext></div></mtext></math>",
    "<math><mtext></select></mtext></math>", "<math><mtext></option></mtext></math>",
    "<math><mtext></head></mtext></math>", "<math><mtext></body></mtext></math>",
    "<math><mtext></html></mtext></math>", "<math><mtext></frameset></mtext></math>",
    "<math><mtext></applet></mtext></math>", "<math><mtext></marquee></mtext></math>",
    "<math><mtext></object></mtext></math>", "<math><mtext></caption></mtext></math>",
    "<math><mtext></td></mtext></math>", "<math><mtext></tr></mtext></math>",
    "<math><mtext></tbody></mtext></math>", "<math><mtext></colgroup></mtext></math>",
    "<math><mtext></col></mtext></math>", "<math><mtext></noscript></mtext></math>",
    "<math><mtext></style></mtext></math>", "<math><mtext></script></mtext></math>",
    "<math><mtext></title></mtext></math>", "<math><mtext></textarea></mtext></math>",
    "<math><mtext></xmp></mtext></math>", "<math><mtext></iframe></mtext></math>",
    "<math><mtext></noembed></mtext></math>", "<math><mtext></noframes></mtext></math>",
    "<math><mtext></plaintext></mtext></math>", "<math><mtext></nobr></mtext></math>",
    "<math><mtext></a></mtext></math>", "<math><mtext></font></mtext></math>",
    "<math><mtext></h1></mtext></math>", "<math><mtext></dd></mtext></math>",
    "<math><mtext></dt></mtext></math>", "<math><mtext></button></mtext></math>",
    "<math><mtext></ul></mtext></math>", "<math><mtext></ol></mtext></math>",
    "<math><mtext></center></mtext></math>", "<math><mtext></address></mtext></math>",
    "<math><mtext></blockquote></mtext></math>", "<math><mtext></details></mtext></math>",
    "<math><mtext></summary></mtext></math>", "<math><mtext></figure></mtext></math>",
    "<math><mtext></main></mtext></math>", "<math><mtext></nav></mtext></math>",
    "<math><mtext></section></mtext></math>", "<math><mtext></article></mtext></math>",
    "<math><mtext></aside></mtext></math>", "<math><mtext></header></mtext></math>",
    "<math><mtext></footer></mtext></math>", "<math><mtext></search></mtext></math>",
    "<math><mtext></dialog></mtext></math>", "<math><mtext></fieldset></mtext></math>",
    "<math><mtext></legend></mtext></math>", "<math><mtext></label></mtext></math>",
    "<math><mtext></output></mtext></math>", "<math><mtext></canvas></mtext></math>",
    "<math><mtext></video></mtext></math>", "<math><mtext></audio></mtext></math>",
    "<math><mtext></source></mtext></math>", "<math><mtext></track></mtext></math>",
    "<math><mtext></img></mtext></math>", "<math><mtext></br></mtext></math>",
    "<math><mtext></hr></mtext></math>", "<math><mtext></input></mtext></math>",
    "<math><mtext></keygen></mtext></math>", "<math><mtext></wbr></mtext></math>",
    "<math><mtext></area></mtext></math>", "<math><mtext></base></mtext></math>",
    "<math><mtext></link></mtext></math>", "<math><mtext></meta></mtext></math>",
    "<math><mtext></param></mtext></math>", "<math><mtext></embed></mtext></math>",
    "<math><mtext></frame></mtext></math>", "<math><mtext></basefont></mtext></math>",
    "<math><mtext></bgsound></mtext></math>", "<math><mtext></image></mtext></math>",
    "<math><mtext></rb></mtext></math>", "<math><mtext></rp></mtext></math>",
    "<math><mtext></rt></mtext></math>", "<math><mtext></rtc></mtext></math>",
    "<math><mtext></ruby></mtext></math>", "<math><mtext></pre></mtext></math>",
    "<math><mtext></listing></mtext></math>", "<math><mtext></xmp></mtext></math>",
    "<math><mtext></optgroup></mtext></math>", "<math><mtext></data></mtext></math>",
    "<math><mtext></time></mtext></math>", "<math><mtext></span></mtext></math>",
    "<math><mtext></i></mtext></math>", "<math><mtext></u></mtext></math>",
    "<math><mtext></s></mtext></math>", "<math><mtext></small></mtext></math>",
    "<math><mtext></big></mtext></math>", "<math><mtext></tt></mtext></math>",
    "<math><mtext></code></mtext></math>", "<math><mtext></em></mtext></math>",
    "<math><mtext></strong></mtext></math>", "<math><mtext></strike></mtext></math>",
    "<math><mtext></h2></mtext></math>", "<math><mtext></h3></mtext></math>",
    "<math><mtext></h4></mtext></math>", "<math><mtext></h5></mtext></math>",
    "<math><mtext></h6></mtext></math>", "<math><mtext></hgroup></mtext></math>",
    "<math><mtext></dir></mtext></math>", "<math><mtext></menu></mtext></math>",
    "<math><mtext></table></mtext></math>", "<math><mtext></thead></mtext></math>",
    "<math><mtext></tfoot></mtext></math>", "<math><mtext></th></mtext></math>",
    "<math><mtext></template></mtext></math>", "<math><mtext></desc></mtext></math>",
    "<math><mtext></foreignObject></mtext></math>", "<math><mtext></annotation-xml></mtext></math>",
    "<math><mtext></mo></mtext></math>", "<math><mtext></mn></mtext></math>",
    "<math><mtext></ms></mtext></math>", "<math><mtext></mtext></mtext></math>",
    "<math><mtext></g></mtext></math>", "<math><mtext></circle></mtext></math>",
    "<math><mtext></UNKNOWN></mtext></math>", "<math><mtext></Mi></mtext></math>",
    "<math><mtext></svg:circle></mtext></math>", "<math><mtext></ ></mtext></math>",
    "<math><mtext></123></mtext></math>", "<math><mtext><p></p></mtext></math>",
    "<math><mtext><table></table></mtext></math>", "<math><mtext><select></select></mtext></math>",
    "<math><mtext><template></template></mtext></math>", "<math><mtext><svg></svg></mtext></math>",
    "<math><mtext><math></math></mtext></math>", "<math><mtext><b><i><p>x</b></i></p></mtext></math>",
    "<math><mtext><a><b><a></b></a></mtext></math>",
    "<math><mtext><table><tr><td><b>x</b></td></tr></table></mtext></math>",
    "<math><mtext><b><table>x</table>y</b></mtext></math>", "<math><mtext><li>a<li>b</mtext></math>",
    "<math><mtext><dd>a<dt>b</mtext></math>", "<math><mtext><h1>a<h2>b</mtext></math>",
    "<math><mtext><button>a<button>b</mtext></math>", "<math><mtext><form><form></mtext></math>",
    "<math><mtext><select><select></mtext></math>", "<math><mtext><table><table></mtext></math>",
    "<math><mtext><caption></caption></mtext></math>", "<math><mtext><td></td></mtext></math>",
    "<math><mtext><tr></tr></mtext></math>", "<math><mtext><tbody></tbody></mtext></math>",
    "<math><mtext><colgroup></colgroup></mtext></math>", "<math><mtext><col></mtext></math>",
    "<math><mtext><frameset></frameset></mtext></math>", "<math><mtext><body></body></mtext></math>",
    "<math><mtext><html></html></mtext></math>", "<math><mtext><head></head></mtext></math>",
    "<math><mtext><p><frameset></frameset></p></mtext></math>",
    "<math><mtext><noscript></noscript></mtext></math>", "<math><mtext><script></script></mtext></math>",
    "<math><mtext><style></style></mtext></math>", "<math><mtext><textarea></textarea></mtext></math>",
    "<math><mtext><title></title></mtext></math>", "<math><mtext><xmp></xmp></mtext></math>",
    "<math><mtext><iframe></iframe></mtext></math>", "<math><mtext><noembed></noembed></mtext></math>",
    "<math><mtext><noframes></noframes></mtext></math>",
    "<math><mtext><plaintext></plaintext></mtext></math>", "<math><mtext><pre>\nx</pre></mtext></math>",
    "<math><mtext><listing>\nx</listing></mtext></math>", "<math><mtext><image></mtext></math>",
    "<math><mtext><isindex></mtext></math>", "<math><mtext><menuitem></mtext></math>",
    "<math><mtext><search></search></mtext></math>", "<math><mtext><dialog></dialog></mtext></math>",
    "<math><mtext><slot></slot></mtext></math>",
    "<math><mtext><custom-element></custom-element></mtext></math>",
    "<math><mtext><b><svg><b></b></svg></b></mtext></math>",
    "<math><mtext><svg><b><p></b></svg></mtext></math>",
    "<math><mtext><svg><g><b><p></b></g></svg></mtext></math>",
    "<math><mtext><math><mi><b><p></b></mi></math></mtext></math>",
    "<math><mtext><math><mi><svg><b><p></b></svg></mi></math></mtext></math>",
    "<math><mtext><math><mi><table><b><p></b></table></mi></math></mtext></math>",
    "<math><mtext><math><mi><select><b></b></select></mi></math></mtext></math>",
    "<math><mtext><math><mi><template><b><p></b></template></mi></math></mtext></math>",
    "<math><mtext><math><mi><b><i><p></b></i></p></mi></math></mtext></math>",
    "<math><mtext><svg><foreignObject><b><p></b></foreignObject></svg></mtext></math>",
    "<math><mtext><svg><title><b><p></b></title></svg></mtext></math>",
    "<math><mtext><svg><desc><b><p></b></desc></svg></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><b><p></b></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><b><p></b></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><svg><b><p></b></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><svg><circle/></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><p></p></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><mi></mi></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><mglyph></mglyph></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><mglyph></mglyph></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><svg><mglyph></mglyph></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><mi><mglyph></mglyph></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><mi><b><p></b></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><mtext><b><p></b></mtext></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><table><b><p></b></table></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><select><b></b></select></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><template><b><p></b></template></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><svg><foreignObject><b><p></b></foreignObject></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><svg><title><b><p></b></title></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><svg><desc><b><p></b></desc></svg></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><b><p></b></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml><svg><b><p></b></svg></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><math><annotation-xml><svg><circle/></svg></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml><math><annotation-xml encoding=\"text/html\"><svg><circle/></svg></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml><svg><circle/></svg></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><p>x</p></annotation-xml></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><svg><circle/></svg></annotation-xml></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><p>x</p></mi></math></annotation-xml></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mtext><p>x</p></mtext></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><mglyph></mglyph></mi></math></annotation-xml></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mtext><mglyph></mglyph></mtext></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><malignmark></malignmark></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mtext><malignmark></malignmark></mtext></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><svg><p>x</p></svg></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><svg><title><p>x</p></title></svg></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><svg><desc><p>x</p></desc></svg></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><svg><foreignObject><p>x</p></foreignObject></svg></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><svg><g><p>x</p></g></svg></mi></math></annotation-xml></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><table><tr><td>x</td></tr></table></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><select><option>x</option></select></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><template><p>x</p></template></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><form><form></form></form></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><li>a<li>b</li></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><dd>a<dt>b</dt></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><h1>a<h2>b</h2></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><button>a<button>b</button></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><table><table></table></table></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><caption>x</caption></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><td>x</td></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><tr><td>x</td></tr></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><tbody><tr><td>x</td></tr></tbody></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><colgroup><col></colgroup></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><frameset><frame></frameset></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><body>x</body></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><html>x</html></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><head>x</head></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><p><frameset></frameset></p></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><noscript>x</noscript></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><script>x</script></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><style>x</style></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><textarea>x</textarea></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><title>x</title></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><xmp>x</xmp></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><iframe>x</iframe></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><noembed>x</noembed></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><noframes>x</noframes></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><plaintext>x</plaintext></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><pre>\nx</pre></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><listing>\nx</listing></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><image></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><isindex></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><menuitem></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><search></search></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><dialog></dialog></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><slot></slot></mi></math></annotation-xml></math></mtext></math>",
    "<math><mtext><math><annotation-xml encoding=\"text/html\"><math><annotation-xml encoding=\"text/html\"><math><mi><custom-element></custom-element></mi></math></annotation-xml></math></mtext></math>",
]

FIXED += FOREIGN_TEMPLATE

# Template as a table scope boundary (parse5 stops only at html and table) and
# frameset-ok after block-level start tags (parse5 sets the flag, the standard
# does not). Every sample here is attributed, never skipped.
SCOPE_AND_FRAMESET = [
    "<table><tr><template><td>x</td><col></template></tr></table>",
    "<table><tr><template><td>x</td><caption>y</caption></template></tr></table>",
    "<table><tr><template><td>x</td><colgroup><col></colgroup></template></tr></table>",
    "<table><tr><template><td>x</td><tbody><tr><td>y</td></tr></tbody></template></tr></table>",
    "<table><tr><template><td>x</td><tr><td>y</td></tr></template></tr></table>",
    "<table><tr><template><td>x</td></tr></table></template>",
    "<table><tr><template><td>x</td></tr></table></tr></table>",
    "<table><tbody><template><td>x</td></table></template></tbody></table>",
    "<table><tr><template><td>x</td><table><tr><td>y</td></tr></table></template></tr></table>",
    "<table><tr><template><td>x</td><form></form></template></tr></table>",
    "<table><tr><template><td>x</td><col></template><col></tr></table>",
    "<table><tr><template><td>x</td><col></template></tr></table>",
    "<div><frameset><frame></frameset>",
    "<p><frameset><frame></frameset>",
    "<ul><li><frameset></frameset>",
    "<section><article><frameset><frame></frameset>",
    "<image type=hidden><frameset><frame></frameset>",
    "<image type=text><frameset><frame></frameset>",
    "<div><frameset><frame></frameset><noframes>x</noframes>",
    "<table><tr><td><div><frameset></frameset></td></tr></table>",
]

FIXED += SCOPE_AND_FRAMESET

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
# Template and foreign content tags (with a weight of one each).
FOREIGN_TAGS = ["template", "svg", "math", "g", "circle", "foreignObject", "desc", "title", "mi",
                "mo", "mn", "ms", "mtext", "annotation-xml", "mglyph", "malignmark", "table", "tr",
                "td", "form", "select", "b", "p"]
TAGS = TABLE_TAGS * 4 + FORMAT_TAGS * 3 + BLOCK_TAGS * 2 + OTHER_TAGS + FOREIGN_TAGS * 2

TEXTS = ["a", "b", "x", " ", "  ", "\n", "\t", "x y", "1", "é", "ا", "😀", "&amp;", "&lt;",
         "&#65;", "&#x80;", "&notit;", "&", "1<2", "a>b", "\"q\"", "'", "]]>", "<![CDATA[x]]>",
         "<?pi?>", "</", "<", "<!--", "-->", "<!x>", "</>", "<3", "\0", "\r\n", "\r"]
COMMENTS = ["", " c ", " a -- b ", "<!--", "-", ">", "&amp;", "x\0y"]
DOCTYPES = ["<!DOCTYPE html>", "<!doctype html PUBLIC \"x\" \"y\">", "<!DOCTYPE>",
            "<!doctype html SYSTEM \"about:legacy-compat\">", "<!doctype html bogus>"]
ATTRS = ["", "", "", " id=x", " class=\"a b\"", " type=hidden", " type=checkbox", " href='?a=1&b=2'",
         " disabled", " a=\"<b>&amp;\"", " data-x=1", " style=\"color:red\"", " lang=ar",
         " dir=rtl", " id", " id=", " a=b c=d", " A=B a=c",
         # foreign content attributes
         " encoding=\"text/html\"", " encoding=application/xhtml+xml", " encoding=text/xml",
         " xlink:href=\"#a\"", " xml:lang=en", " xml:space=preserve", " xmlns=\"http://www.w3.org/2000/svg\"",
         " xmlns:xlink=\"http://www.w3.org/1999/xlink\"", " viewbox=\"0 0 1 1\"", " definitionurl=x",
         " color=red", " face=x", " size=1"]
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
            self_closing = tag in VOID or rng.random() < 0.15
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


# Fragment context elements used by the fragment modes.
FRAGMENT_CONTEXTS = [
    "div", "p", "table", "tbody", "tr", "td", "th", "caption", "colgroup", "select", "option",
    "template", "html", "head", "body", "frameset", "form", "button", "ul", "li", "a",
    "noscript", "script", "style", "title", "textarea", "xmp", "iframe", "noembed", "noframes",
    "plaintext",
    "svg:svg", "svg:g", "svg:foreignObject", "svg:desc", "svg:title", "svg:script",
    "math:math", "math:mi", "math:mo", "math:mn", "math:ms", "math:mtext", "math:annotation-xml",
]

SECTION_END_TAG = re.compile(r"</(?:tbody|tfoot|thead)\s*>", re.IGNORECASE)
FORM_TAG = re.compile(r"</?form(?=[\s/>])[^>]*>", re.IGNORECASE)
FRAMESET_TAG = re.compile(r"</?frameset(?=[\s/>])[^>]*>", re.IGNORECASE)
# The block-level list of the "in body" insertion mode: parse5 sets the
# frameset-ok flag to "not ok" for these start tags, the standard does not.
FRAMESET_OK_TAG = re.compile(
    r"<(?:address|article|aside|blockquote|center|details|dialog|dir|div|dl|fieldset|figcaption|"
    r"figure|footer|header|hgroup|main|menu|nav|ol|p|search|section|summary|ul)(?=[\s/>])",
    re.IGNORECASE)
TEMPLATE_START_TAG = re.compile(r"<template(?=[\s/>])[^>]*>", re.IGNORECASE)
TABLE_STRUCTURE_TAG = re.compile(
    r"</?(?:caption|col|colgroup|table|tbody|tfoot|thead|td|th|tr)(?=[\s/>])[^>]*>", re.IGNORECASE)


def reduce_section_end_tags(sample: str, context: str | None) -> str | None:
    reduced = SECTION_END_TAG.sub("", sample)
    return reduced if reduced != sample else None


def reduce_foreign_cdata(sample: str, context: str | None) -> str | None:
    if context is None or ":" not in context or "<![cdata[" not in sample.lower():
        return None
    return sample.replace("<![CDATA[", "<!x").replace("<![cdata[", "<!x")


def reduce_foreign_nul(sample: str, context: str | None) -> str | None:
    if context is None or ":" not in context or "\0" not in sample:
        return None
    return sample.replace("\0", "")


def reduce_template_form(sample: str, context: str | None) -> str | None:
    lowered = sample.lower()
    if not ("<template" in lowered or context == "template") or "<form" not in lowered:
        return None
    return FORM_TAG.sub("", sample)


def reduce_frameset_ok(sample: str, context: str | None) -> str | None:
    frameset = FRAMESET_TAG.search(sample)
    if frameset is None or FRAMESET_OK_TAG.search(sample, 0, frameset.start()) is None:
        return None
    return FRAMESET_TAG.sub("", sample)


def reduce_template_table_scope(sample: str, context: str | None) -> str | None:
    template = TEMPLATE_START_TAG.search(sample)
    if template is None:
        return None
    tail = sample[template.end():]
    reduced_tail = TABLE_STRUCTURE_TAG.sub("", tail)
    if reduced_tail == tail:
        return None
    return sample[:template.end()] + reduced_tail


# (reason, reduction) in the order they are tried; each reduction returns the
# reduced sample, or None when the construct it removes is not in the sample.
REDUCTIONS = [
    ("parse5 legacy in-row section end tag", reduce_section_end_tags),
    ("parse5 does not recognize CDATA sections in fragment parsing", reduce_foreign_cdata),
    ("parse5 merges consecutive NUL characters in fragment parsing", reduce_foreign_nul),
    ("parse5 older form rule inside template contents", reduce_template_form),
    ("parse5 sets frameset-ok to not ok for block-level start tags", reduce_frameset_ok),
    ("parse5 does not treat template as a table scope boundary", reduce_template_table_scope),
]


def classify(sample: str, context: str | None = None) -> str:
    """compared | reference-deviation"""
    lowered = sample.lower()
    if context == "select":
        # parse5 resets the insertion mode to its legacy "in select" mode for a
        # select fragment context element; the standard uses the "in body" rules.
        return "reference-deviation"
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


def dump_reference(samples: list[str], parse5_dir: Path, context: str | None,
                   scripting: bool) -> list[str]:
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as handle:
        json.dump(samples, handle)
        path = handle.name
    try:
        env = dict(os.environ, NODE_PATH=str(parse5_dir))
        command = ["node", str(DUMPER_JS), path]
        if context is not None:
            command.append(context)
        if not scripting:
            command.append("no-scripting")
        done = subprocess.run(command, capture_output=True, text=True, env=env)
        if done.returncode != 0:
            sys.stderr.write(done.stderr)
            raise SystemExit("difftest_html: the reference dumper failed")
        return done.stdout.split("\n")[:-1]
    finally:
        os.unlink(path)


def dump_engine(samples: list[str], binary: Path, context: str | None,
                scripting: bool) -> tuple[list[str | None], list[str]]:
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
        if context is None:
            command = [str(binary), "--batch" if scripting else "--batch-no-scripting", path]
        else:
            command = [str(binary), "--batch-fragment", context, path]
        done = subprocess.run(command, capture_output=True, text=True, timeout=300)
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
    left, left_notes = dump_engine(samples[:middle], binary, context, scripting)
    right, right_notes = dump_engine(samples[middle:], binary, context, scripting)
    return left + right, notes + left_notes + right_notes


def agree_on(binary: Path, parse5_dir: Path, sample: str, context: str | None,
             scripting: bool) -> bool:
    engine, _ = dump_engine([sample], binary, context, scripting)
    reference = dump_reference([sample], parse5_dir, context, scripting)
    return engine[0] is not None and engine[0] == reference[0]


def compare_mode(samples: list[str], kinds: list[str], binary: Path, parse5_dir: Path,
                 context: str | None, scripting: bool, max_report: int,
                 show_skipped: bool) -> dict[str, object]:
    mode = "document" if context is None and scripting else (
        "document-noscript" if context is None else f"fragment:{context}")
    reference = dump_reference(samples, parse5_dir, context, scripting)
    engine, crash_notes = dump_engine(samples, binary, context, scripting)
    if len(reference) != len(samples):
        print(f"difftest_html: reference dumper returned {len(reference)} lines for {len(samples)} samples",
              file=sys.stderr)
        raise SystemExit(2)

    mismatches: list[dict[str, object]] = []
    attributed: list[dict[str, object]] = []
    skipped = 0
    compared = 0
    for index, sample in enumerate(samples):
        if classify(sample, context) != "compared":
            skipped += 1
            if show_skipped:
                print(f"  skipped ({mode}): {sample!r}")
            continue
        compared += 1
        if engine[index] == reference[index]:
            continue
        entry = {
            "mode": mode,
            "index": index,
            "kind": kinds[index],
            "sample": sample,
            "ultra": engine[index],
            "reference": reference[index],
        }
        reductions: list[tuple[str, str]] = []
        for name, apply in REDUCTIONS:
            reduced = apply(sample, context)
            if reduced is not None:
                reductions.append((name, reduced))
        reason = None
        for candidate, reduced in reductions:
            if agree_on(binary, parse5_dir, reduced, context, scripting):
                reason = candidate
                break
        if reason is None and len(reductions) > 1:
            # Apply every reduction to the same sample: the reductions are
            # independent text substitutions, so apply them one after another.
            combined = sample
            for _, apply in REDUCTIONS:
                reduced = apply(combined, context)
                if reduced is not None:
                    combined = reduced
            if combined != sample and agree_on(binary, parse5_dir, combined, context, scripting):
                reason = " + ".join(candidate for candidate, _ in reductions)
        if reason is not None:
            entry["reason"] = reason
            attributed.append(entry)
            continue
        mismatches.append(entry)

    crashes = sum(1 for dump in engine if dump is None)
    print(f"difftest_html: mode={mode} samples={len(samples)} compared={compared} "
          f"skipped_reference_deviation={skipped} mismatches={len(mismatches)} "
          f"attributed_reference_deviations={len(attributed)} crashes={crashes}")
    for note in crash_notes:
        print(f"difftest_html: note: {note}")
    for entry in attributed[:max_report]:
        print(f"--- attributed deviation #{entry['index']} ({entry['kind']}, {entry['mode']}): "
              f"{entry['reason']}")
        print(f"  sample:    {entry['sample']!r}")
        print(f"  ultra:     {entry['ultra']}")
        print(f"  reference: {entry['reference']}")
    if len(attributed) > max_report:
        print(f"... {len(attributed) - max_report} more attributed deviation(s)")
    for mismatch in mismatches[:max_report]:
        print(f"--- mismatch #{mismatch['index']} ({mismatch['kind']}, {mismatch['mode']})")
        print(f"  sample:    {mismatch['sample']!r}")
        print(f"  ultra:     {mismatch['ultra']}")
        print(f"  reference: {mismatch['reference']}")
    if len(mismatches) > max_report:
        print(f"... {len(mismatches) - max_report} more mismatch(es); use --max-report or --report")
    return {
        "mode": mode,
        "samples": len(samples),
        "compared": compared,
        "skipped_reference_deviation": skipped,
        "mismatches": mismatches,
        "attributed_reference_deviations": attributed,
        "crashes": crashes,
        "crash_notes": crash_notes,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--parse5", default=os.environ.get("ULTRA_DIFFTEST_PARSE5", "/tmp/oracle8/node_modules"),
                        help="directory that contains the parse5 package, version 8 or newer "
                             "(default: %(default)s)")
    parser.add_argument("--engine-dump", help="use this html_dump binary instead of building it")
    parser.add_argument("--samples", type=int, default=3000, help="number of random samples (default: %(default)s)")
    parser.add_argument("--seed", type=int, default=1, help="random seed (default: %(default)s)")
    parser.add_argument("--corpus-only", action="store_true", help="run only the fixed corpus")
    parser.add_argument("--contexts", help="comma-separated fragment context elements "
                                           "(default: the built-in list; 'none' disables fragment modes)")
    parser.add_argument("--no-fragments", action="store_true", help="skip the fragment modes")
    parser.add_argument("--no-noscript", action="store_true",
                        help="skip the document mode with scripting disabled")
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

    modes: list[tuple[str | None, bool]] = [(None, True)]
    if not args.no_noscript:
        modes.append((None, False))
    contexts: list[str] = []
    if not args.no_fragments:
        if args.contexts is None:
            contexts = list(FRAGMENT_CONTEXTS)
        elif args.contexts.lower() != "none":
            contexts = [item.strip() for item in args.contexts.split(",") if item.strip()]
    modes.extend((context, True) for context in contexts)

    results = [compare_mode(samples, kinds, binary, parse5_dir, context, scripting, args.max_report,
                            args.show_skipped)
               for context, scripting in modes]

    total_compared = sum(int(result["compared"]) for result in results)
    total_mismatches = sum(len(result["mismatches"]) for result in results)
    total_attributed = sum(len(result["attributed_reference_deviations"]) for result in results)
    total_crashes = sum(int(result["crashes"]) for result in results)
    print(f"difftest_html: TOTAL modes={len(results)} compared={total_compared} "
          f"mismatches={total_mismatches} attributed_reference_deviations={total_attributed} "
          f"crashes={total_crashes}")

    if args.report:
        Path(args.report).write_text(json.dumps({
            "seed": args.seed,
            "fixed": kinds.count("fixed"),
            "random": kinds.count("random"),
            "modes": results,
            "total_compared": total_compared,
            "total_mismatches": total_mismatches,
            "total_attributed_reference_deviations": total_attributed,
            "total_crashes": total_crashes,
        }, ensure_ascii=False, indent=2), encoding="utf-8")
    return 1 if total_mismatches or total_crashes else 0


if __name__ == "__main__":
    sys.exit(main())
