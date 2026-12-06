// Ultra Web Engine — HTML tokenizer / parser / DOM / serializer tests.
// Self-contained harness (no external framework), exit code 0 only when every
// check passes. Run through UBuild:  python3 tools/uboot/uboot.py test engine_html_tests
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "ultra/engine/html/dom.hpp"
#include "ultra/engine/html/parser.hpp"
#include "ultra/engine/html/tokenizer.hpp"

using namespace ultra::engine::html;

static int g_checks = 0;
static int g_fail = 0;
#define CHECK(cond, msg)                                                        \
  do {                                                                          \
    ++g_checks;                                                                 \
    if (!(cond)) {                                                              \
      std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, msg);                   \
      ++g_fail;                                                                 \
    }                                                                           \
  } while (0)

#define CHECK_EQ(actual, expected, msg)                                         \
  do {                                                                          \
    ++g_checks;                                                                 \
    const std::string a_ = (actual);                                            \
    const std::string e_ = (expected);                                          \
    if (a_ != e_) {                                                             \
      std::fprintf(stderr, "FAIL [%d]: %s\n  expected: %s\n  actual:   %s\n",   \
                   __LINE__, msg, e_.c_str(), a_.c_str());                      \
      ++g_fail;                                                                 \
    }                                                                           \
  } while (0)

// ----------------------------------------------------------------- helpers

namespace {

struct Collector final : TokenSink {
  std::vector<Token> tokens;
  void Emit(Token&& token) override { tokens.push_back(std::move(token)); }
};

std::string Describe(const std::vector<Token>& tokens) {
  std::string out;
  for (const Token& t : tokens) {
    switch (t.type) {
      case TokenType::kDoctype:
        out += "!doctype(" + t.name + "|" + t.public_id + "|" + t.system_id + "|" +
               (t.force_quirks ? "quirks" : "ok") + ")";
        break;
      case TokenType::kStartTag:
        out += "<" + t.name;
        for (const Attribute& a : t.attributes) out += " " + a.name + "=" + a.value;
        out += t.self_closing ? "/>" : ">";
        break;
      case TokenType::kEndTag:
        out += "</" + t.name + ">";
        break;
      case TokenType::kComment:
        out += "<!--" + t.data + "-->";
        break;
      case TokenType::kCharacter:
        out += t.data;
        break;
      case TokenType::kEndOfFile:
        out += "~EOF";
        break;
    }
  }
  return out;
}

std::string Tokens(std::string_view html, std::vector<ParseError>* errors = nullptr) {
  Collector collector;
  Tokenizer tokenizer(html, collector);
  tokenizer.Run();
  if (errors != nullptr) *errors = tokenizer.errors();
  return Describe(collector.tokens);
}

// Switches the tokenizer state right after the first start tag, the way the
// tree builder does for RCDATA / RAWTEXT / script data / PLAINTEXT elements.
std::string TokensInTextMode(std::string_view html, TokenizerState state) {
  struct Switcher final : TokenSink {
    Tokenizer* tokenizer = nullptr;
    TokenizerState state = TokenizerState::kData;
    std::vector<Token> tokens;
    void Emit(Token&& token) override {
      if (token.type == TokenType::kStartTag) tokenizer->SetState(state);
      tokens.push_back(std::move(token));
    }
  } collector;
  Tokenizer tokenizer(html, collector);
  collector.tokenizer = &tokenizer;
  collector.state = state;
  tokenizer.Run();
  return Describe(collector.tokens);
}

void Dump(const Node& node, std::string& out) {
  switch (node.type()) {
    case NodeType::kDocument:
      out += "doc";
      break;
    case NodeType::kDocumentFragment:
      out += "frag";
      break;
    case NodeType::kDocumentType:
      out += "!doctype(" + static_cast<const DocumentType&>(node).name() + ")";
      return;
    case NodeType::kComment:
      out += "<!--" + static_cast<const Comment&>(node).data() + "-->";
      return;
    case NodeType::kText:
      out += "#" + static_cast<const Text&>(node).data();
      return;
    case NodeType::kElement: {
      const Element& element = static_cast<const Element&>(node);
      out += element.tag_name();
      for (const Attribute& a : element.attributes()) out += "[" + a.name + "=" + a.value + "]";
      break;
    }
  }
  if (node.has_children()) {
    out += "(";
    bool first = true;
    for (const std::unique_ptr<Node>& child : node.children()) {
      if (!first) out += ",";
      first = false;
      Dump(*child, out);
    }
    out += ")";
  }
}

std::string Tree(std::string_view html) {
  ParseResult result = ParseDocument(html);
  std::string out;
  Dump(*result.document, out);
  return out;
}

bool HasError(const ParseResult& result, const char* code) {
  for (const ParseError& error : result.errors) {
    if (std::string_view(error.code) == code) return true;
  }
  return false;
}

int CountChildElements(const Element* parent, std::string_view tag_name) {
  int count = 0;
  if (parent == nullptr) return 0;
  for (const std::unique_ptr<Node>& child : parent->children()) {
    if (child->type() == NodeType::kElement &&
        static_cast<const Element*>(child.get())->tag_name() == tag_name) {
      ++count;
    }
  }
  return count;
}

std::string ReadFile(const char* path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

}  // namespace

// ------------------------------------------------------------- tokenizer

static void TestTokenizerBasics() {
  CHECK_EQ(Tokens(""), "~EOF", "empty input emits only EOF");
  CHECK_EQ(Tokens("hi"), "hi~EOF", "plain text");
  CHECK_EQ(Tokens("<p>hi</p>"), "<p>hi</p>~EOF", "simple element");
  CHECK_EQ(Tokens("<DIV CLASS=x>"), "<div class=x>~EOF", "tag and attribute names are lowercased");
  CHECK_EQ(Tokens("<br/>"), "<br/>~EOF", "self-closing flag");
  CHECK_EQ(Tokens("<a href='x' id=y data-z=\"1\">"),
           "<a href=x id=y data-z=1>~EOF", "quoted and unquoted attributes");
  CHECK_EQ(Tokens("<a href=x HREF=y>"), "<a href=x>~EOF", "duplicate attributes: first wins");
  CHECK_EQ(Tokens("<a href=\"x\"y>"), "<a href=x y=>~EOF", "missing whitespace between attributes");
  CHECK_EQ(Tokens("<a href=/foo>"), "<a href=/foo>~EOF", "solidus inside unquoted value");
  CHECK_EQ(Tokens("<a b = c >"), "<a b=c>~EOF", "whitespace around equals");
  CHECK_EQ(Tokens("</p class=x>"), "</p>~EOF", "end tag keeps only its name");
  CHECK_EQ(Tokens("a\r\nb\rc\nd"), "a\nb\nc\nd~EOF", "CRLF and CR normalize to LF");
  CHECK_EQ(Tokens(std::string_view("<a\0b>", 5)), "<a\xEF\xBF\xBD" "b>~EOF",
           "NUL in tag name becomes U+FFFD");
  // The data state emits U+0000 unchanged; tree construction ignores such
  // character tokens ("in body"). The text states replace it with U+FFFD.
  CHECK_EQ(Tokens(std::string_view("x\0y", 3)), std::string("x\0y~EOF", 7),
           "NUL in the data state is emitted unchanged");
  const TokenizerState text_states[] = {TokenizerState::kRCDATA, TokenizerState::kRAWTEXT,
                                        TokenizerState::kScriptData, TokenizerState::kPlaintext};
  for (TokenizerState state : text_states) {
    CHECK_EQ(TokensInTextMode(std::string_view("<s>x\0y", 6), state),
             "<s>x\xEF\xBF\xBD" "y~EOF", "NUL in a text state becomes U+FFFD");
  }
}

static void TestTokenizerTagOpenEdgeCases() {
  CHECK_EQ(Tokens("<"), "<~EOF", "lone less-than sign is text");
  CHECK_EQ(Tokens("</"), "</~EOF", "lone end tag open is text");
  CHECK_EQ(Tokens("<>"), "<>~EOF", "empty tag open is text");
  CHECK_EQ(Tokens("</>"), "~EOF", "empty end tag is dropped");
  CHECK_EQ(Tokens("<1a>"), "<1a>~EOF", "digit after less-than is text");
  CHECK_EQ(Tokens("<a<b>"), "<a<b>~EOF", "less-than inside a tag name is part of the name");
  CHECK_EQ(Tokens("<?pi?>"), "<!--?pi?-->~EOF", "processing instruction becomes a bogus comment");
  CHECK_EQ(Tokens("</ >"), "<!-- -->~EOF", "end tag open with space becomes a bogus comment");
  CHECK_EQ(Tokens("<!bogus>"), "<!--bogus-->~EOF", "unknown markup declaration becomes a comment");
  CHECK_EQ(Tokens("<![CDATA[x]]>"), "<!--[CDATA[x]]-->~EOF", "CDATA in HTML content is a bogus comment");
}

static void TestTokenizerCommentsAndDoctype() {
  CHECK_EQ(Tokens("<!-- x -->"), "<!-- x -->~EOF", "comment");
  CHECK_EQ(Tokens("<!-->"), "<!---->~EOF", "abruptly closed empty comment");
  CHECK_EQ(Tokens("<!--->"), "<!---->~EOF", "abruptly closed empty comment with dash");
  CHECK_EQ(Tokens("<!-- a -- b -->"), "<!-- a -- b -->~EOF", "dashes inside a comment");
  CHECK_EQ(Tokens("<!-- a --!>"), "<!-- a -->~EOF", "comment closed with bang");
  CHECK_EQ(Tokens("<!-- <!-->"), "<!-- <!-->~EOF", "nested comment opener is text");
  CHECK_EQ(Tokens("<!-- x"), "<!-- x-->~EOF", "EOF inside a comment closes it");
  CHECK_EQ(Tokens("<!doctype html>"), "!doctype(html|||ok)~EOF", "doctype");
  CHECK_EQ(Tokens("<!DOCTYPE HTML>"), "!doctype(html|||ok)~EOF", "doctype name is lowercased");
  CHECK_EQ(Tokens("<!DOCTYPE>"), "!doctype(|||quirks)~EOF", "missing doctype name forces quirks");
  CHECK_EQ(Tokens("<!doctype"), "!doctype(|||quirks)~EOF", "EOF in doctype forces quirks");
  CHECK_EQ(Tokens("<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01//EN\" \"http://x\">"),
           "!doctype(html|-//W3C//DTD HTML 4.01//EN|http://x|ok)~EOF", "doctype public and system ids");
  CHECK_EQ(Tokens("<!DOCTYPE html SYSTEM 'about:legacy-compat'>"),
           "!doctype(html||about:legacy-compat|ok)~EOF", "doctype system id only");
  CHECK_EQ(Tokens("<!DOCTYPE html bogus>"), "!doctype(html|||quirks)~EOF", "bogus doctype forces quirks");
}

static void TestTokenizerCharacterReferences() {
  CHECK_EQ(Tokens("&amp;"), "&~EOF", "named reference with semicolon");
  CHECK_EQ(Tokens("&amp"), "&~EOF", "legacy named reference without semicolon");
  CHECK_EQ(Tokens("&ampx"), "&x~EOF", "legacy reference followed by a letter");
  CHECK_EQ(Tokens("&notin;"), "\xE2\x88\x89~EOF", "longest match wins (notin)");
  CHECK_EQ(Tokens("&noti"), "\xC2\xAC" "i~EOF", "longest match wins (not + i)");
  CHECK_EQ(Tokens("&NotEqualTilde;"), "\xE2\x89\x82\xCC\xB8~EOF", "two code point reference");
  CHECK_EQ(Tokens("&unknown;"), "&unknown;~EOF", "unknown reference stays literal");
  CHECK_EQ(Tokens("&"), "&~EOF", "lone ampersand");
  CHECK_EQ(Tokens("&;"), "&;~EOF", "ampersand semicolon");
  CHECK_EQ(Tokens("a & b"), "a & b~EOF", "ampersand surrounded by spaces");
  CHECK_EQ(Tokens("&#65;&#x42;"), "AB~EOF", "decimal and hexadecimal references");
  CHECK_EQ(Tokens("&#128;"), "\xE2\x82\xAC~EOF", "0x80 maps through Windows-1252");
  CHECK_EQ(Tokens("&#129;"), "\xC2\x81~EOF", "0x81 has no Windows-1252 mapping");
  CHECK_EQ(Tokens("&#0;"), "\xEF\xBF\xBD~EOF", "null reference becomes U+FFFD");
  CHECK_EQ(Tokens("&#xD800;"), "\xEF\xBF\xBD~EOF", "surrogate reference becomes U+FFFD");
  CHECK_EQ(Tokens("&#x110000;"), "\xEF\xBF\xBD~EOF", "out of range reference becomes U+FFFD");
  CHECK_EQ(Tokens("&#x;"), "&#x;~EOF", "hex reference without digits stays literal");
  CHECK_EQ(Tokens("&#;"), "&#;~EOF", "decimal reference without digits stays literal");
  CHECK_EQ(Tokens("&#65"), "A~EOF", "missing semicolon after numeric reference");
  // Inside attributes the legacy no-semicolon forms stay literal before '=' or alphanumerics.
  CHECK_EQ(Tokens("<a href='?a=1&amp=2'>"), "<a href=?a=1&amp=2>~EOF", "legacy reference before '=' in attribute");
  CHECK_EQ(Tokens("<a href='?a=1&amp;'>"), "<a href=?a=1&>~EOF", "reference with semicolon in attribute");
  CHECK_EQ(Tokens("<a title='&noti'>"), "<a title=&noti>~EOF", "legacy reference before a letter in attribute");
  CHECK_EQ(Tokens("<a title='&amp'>"), "<a title=&>~EOF", "legacy reference at end of attribute");
  std::vector<ParseError> errors;
  Tokens("&unknown; &#x; &amp", &errors);
  CHECK(errors.size() == 3, "three parse errors for unknown/absent-digit/missing-semicolon references");
}

static void TestTokenizerTextModes() {
  // RCDATA (title, textarea): references are decoded, tags are text.
  CHECK_EQ(TokensInTextMode("<title>a &amp; b</title>", TokenizerState::kRCDATA),
           "<title>a & b</title>~EOF", "RCDATA decodes references");
  CHECK_EQ(TokensInTextMode("<textarea><b>x</b></textarea>", TokenizerState::kRCDATA),
           "<textarea><b>x</b></textarea>~EOF", "RCDATA treats tags as text");
  CHECK_EQ(TokensInTextMode("<title><title></title>", TokenizerState::kRCDATA),
           "<title><title></title>~EOF", "only the matching end tag closes RCDATA");
  // RAWTEXT (style, iframe): nothing is decoded.
  CHECK_EQ(TokensInTextMode("<style>a < b & c</style>", TokenizerState::kRAWTEXT),
           "<style>a < b & c</style>~EOF", "RAWTEXT keeps everything");
  CHECK_EQ(TokensInTextMode("<style></sty</style>", TokenizerState::kRAWTEXT),
           "<style></sty</style>~EOF", "non-matching end tag in RAWTEXT is text");
  CHECK_EQ(TokensInTextMode("<style>x</style >", TokenizerState::kRAWTEXT),
           "<style>x</style>~EOF", "matching end tag with trailing whitespace");
  // Script data, including the escaped / double escaped states.
  CHECK_EQ(TokensInTextMode("<script>var a = \"</scr\" + \"ipt>\";</script>",
                            TokenizerState::kScriptData),
           "<script>var a = \"</scr\" + \"ipt>\";</script>~EOF", "split end tag in script data");
  CHECK_EQ(TokensInTextMode("<script><!--<script></script>--></script>",
                            TokenizerState::kScriptData),
           "<script><!--<script></script>--></script>~EOF", "double escaped script data");
  CHECK_EQ(TokensInTextMode("<script><!-- a < b --></script>", TokenizerState::kScriptData),
           "<script><!-- a < b --></script>~EOF", "escaped script data with less-than");
  CHECK_EQ(TokensInTextMode("<script>if (x) { a < b }</script>", TokenizerState::kScriptData),
           "<script>if (x) { a < b }</script>~EOF", "comparison in script data");
  // PLAINTEXT never leaves the state.
  CHECK_EQ(TokensInTextMode("<plaintext><b>&amp;", TokenizerState::kPlaintext),
           "<plaintext><b>&amp;~EOF", "PLAINTEXT consumes the rest");
}

static void TestUtf8() {
  std::vector<char32_t> out;
  CHECK(Utf8Decode("abc", &out) && out.size() == 3, "ASCII decodes");
  CHECK(Utf8Decode("\xD8\xA7\xD9\x84\xD8\xB9", &out) && out.size() == 3 && out[0] == 0x0627,
        "Arabic text decodes");
  CHECK(Utf8Decode("\xF0\x9F\x98\x80", &out) && out.size() == 1 && out[0] == 0x1F600,
        "4-byte sequence decodes");
  // Ill-formed input yields one U+FFFD per maximal subpart (Encoding Standard,
  // "UTF-8 decoder"), so a rejected lead byte and each stray continuation byte
  // are replaced separately.
  CHECK(!Utf8Decode("\xC0\x80", &out) && out.size() == 2 && out[0] == 0xFFFD && out[1] == 0xFFFD,
        "overlong 2-byte sequence rejected");
  CHECK(!Utf8Decode("\xE0\x80\x80", &out) && out.size() == 3, "overlong 3-byte sequence rejected");
  CHECK(!Utf8Decode("\xF0\x80\x80\x80", &out) && out.size() == 4, "overlong 4-byte sequence rejected");
  CHECK(!Utf8Decode("\xED\xA0\x80", &out) && out.size() == 3 && out[0] == 0xFFFD, "surrogate rejected");
  CHECK(!Utf8Decode("\xF4\x90\x80\x80", &out) && out.size() == 4 && out[0] == 0xFFFD,
        "code point above U+10FFFF rejected");
  CHECK(!Utf8Decode("\xF5\x80", &out) && out.size() == 2, "invalid lead byte rejected");
  CHECK(!Utf8Decode("\xE2\x82", &out) && out.size() == 1 && out[0] == 0xFFFD, "truncated sequence rejected");
  CHECK(!Utf8Decode("\xE2\x82" "A", &out) && out.size() == 2 && out[0] == 0xFFFD && out[1] == 'A',
        "truncated sequence keeps the following character");
  CHECK(Utf8Decode("\xEF\xBF\xBD", &out) && out.size() == 1 && out[0] == 0xFFFD, "literal U+FFFD decodes");
  CHECK(Utf8Decode("a\r\nb\rc", &out) && out.size() == 5 && out[1] == '\n' && out[3] == '\n',
        "CRLF and CR normalize to LF");
  CHECK_EQ(Utf8Encode(0x41), "A", "encode ASCII");
  CHECK_EQ(Utf8Encode(0x0627), "\xD8\xA7", "encode 2-byte");
  CHECK_EQ(Utf8Encode(0x20AC), "\xE2\x82\xAC", "encode 3-byte");
  CHECK_EQ(Utf8Encode(0x1F600), "\xF0\x9F\x98\x80", "encode 4-byte");
  CHECK_EQ(Utf8Encode(0xD800), "\xEF\xBF\xBD", "encoding a surrogate yields U+FFFD");
}

// ----------------------------------------------------------------- parser

static void TestParserDocumentStructure() {
  CHECK_EQ(Tree(""), "doc(html(head,body))", "empty document still has html/head/body");
  CHECK_EQ(Tree("hi"), "doc(html(head,body(#hi)))", "text goes into body");
  CHECK_EQ(Tree("<p>hi"), "doc(html(head,body(p(#hi))))", "unclosed p");
  CHECK_EQ(Tree("<!doctype html><html><head><title>x</title></head><body><p>hi</p></body></html>"),
           "doc(!doctype(html),html(head(title(#x)),body(p(#hi))))", "explicit document structure");
  CHECK_EQ(Tree("  \n <html lang=ar dir=rtl>"), "doc(html[lang=ar][dir=rtl](head,body))",
           "leading whitespace is ignored, html attributes kept");
  CHECK_EQ(Tree("<!-- c --><html><!-- in head --><body><!-- in body -->"),
           "doc(<!-- c -->,html(<!-- in head -->,head,body(<!-- in body -->)))", "comments at each level");
  CHECK_EQ(Tree("<html><head><!-- h --></head><body><!-- b --></body>"),
           "doc(html(head(<!-- h -->),body(<!-- b -->)))", "comments inside head and body");
  CHECK_EQ(Tree("<head><meta charset=utf-8><link rel=stylesheet href=a.css></head>"),
           "doc(html(head(meta[charset=utf-8],link[rel=stylesheet][href=a.css]),body))", "head elements");
  CHECK_EQ(Tree("<body>a</body>b"), "doc(html(head,body(#ab)))", "content after </body> returns to body");
  CHECK_EQ(Tree("<body><p>a</body>b"), "doc(html(head,body(p(#ab))))",
           "content after </body> goes into the still-open element");
  CHECK_EQ(Tree("<body>a</body><!-- c -->"), "doc(html(head,body(#a),<!-- c -->))",
           "comment after </body> is appended to html");
  CHECK_EQ(Tree("<body>a</body></html><!-- d -->"), "doc(html(head,body(#a)),<!-- d -->)",
           "comment after </html> is appended to the document");
  CHECK_EQ(Tree("<frameset><frame src=a></frameset>"),
           "doc(html(head,frameset(frame[src=a])))", "frameset document");
  CHECK_EQ(Tree("<frameset>  <frame src=a>"),
           "doc(html(head,frameset(#  ,frame[src=a])))", "whitespace in frameset is inserted");
  CHECK_EQ(Tree("<frameset></frameset></frameset>"),
           "doc(html(head,frameset))", "a second </frameset> at the root is ignored");
  CHECK_EQ(Tree("<frameset></frameset></html><!--c-->"),
           "doc(html(head,frameset),<!--c-->)", "comment after after frameset goes to the document");
  CHECK_EQ(Tree("<frameset></frameset></html>x"),
           "doc(html(head,frameset))", "text after after frameset is ignored");
  CHECK_EQ(Tree("<frameset></frameset></html><p>x"),
           "doc(html(head,frameset))", "start tags after after frameset are ignored");
  // noframes is a raw text element handled by the "in head" rules in every mode.
  CHECK_EQ(Tree("<head><noframes><b>x</noframes></head>"),
           "doc(html(head(noframes(#<b>x)),body))", "noframes in head is RAWTEXT");
  CHECK_EQ(Tree("<body><noframes>a</noframes>"),
           "doc(html(head,body(noframes(#a))))", "noframes in body follows the in head rules");
  CHECK_EQ(Tree("<frameset><noframes>a</noframes>"),
           "doc(html(head,frameset(noframes(#a))))", "noframes in frameset");
  CHECK_EQ(Tree("<frameset><frame src=a></frameset><noframes>b</noframes>"),
           "doc(html(head,frameset(frame[src=a]),noframes(#b)))", "noframes after frameset");
  CHECK_EQ(Tree("<frameset></frameset></html><noframes>c"),
           "doc(html(head,frameset,noframes(#c)))", "noframes after after frameset");
  // The frameset-ok flag decides whether a frameset may still replace the body.
  CHECK_EQ(Tree(" <frameset>"), "doc(html(head,frameset))",
           "a frameset replaces an implied body");
  CHECK_EQ(Tree("<body><frameset>"), "doc(html(head,body))",
           "an explicit body start tag closes the frameset window");
  CHECK_EQ(Tree("x<frameset>"), "doc(html(head,body(#x)))", "text closes the frameset window");
  CHECK_EQ(Tree("<p><frameset>"), "doc(html(head,frameset))",
           "a p element does not close the frameset window");
  CHECK_EQ(Tree("<input type=hidden><frameset>"), "doc(html(head,frameset))",
           "a hidden input keeps the frameset window open");
  CHECK_EQ(Tree("<input TYPE=HIDDEN><frameset>"), "doc(html(head,frameset))",
           "type=hidden is matched ASCII case-insensitively");
  CHECK_EQ(Tree("<input><frameset>"), "doc(html(head,body(input)))",
           "a visible input closes the frameset window");
  // Elements that belong in the head after </head> go back into the head.
  CHECK_EQ(Tree("<head></head><style>a</style><body>b"),
           "doc(html(head(style(#a)),body(#b)))", "style after </head> goes back into head");
  CHECK_EQ(Tree("<head></head><title>t</title><body>b"),
           "doc(html(head(title(#t)),body(#b)))", "title after </head> goes back into head");
  ParseResult result = ParseDocument("<!doctype html><p>ok");
  CHECK(result.errors.empty(), "well-formed document has no parse errors");
  CHECK(result.document->document_element() != nullptr && result.document->head() != nullptr &&
            result.document->body() != nullptr,
        "document_element/head/body accessors");
}

static void TestParserElements() {
  CHECK_EQ(Tree("<br><img src=a>"), "doc(html(head,body(br,img[src=a])))", "void elements have no children");
  CHECK_EQ(Tree("a</br>b"), "doc(html(head,body(#a,br,#b)))", "</br> is treated as <br>");
  CHECK_EQ(Tree("<image src=a>"), "doc(html(head,body(img[src=a])))", "<image> is an alias of <img>");
  CHECK_EQ(Tree("<p>a<p>b"), "doc(html(head,body(p(#a),p(#b))))", "p closes p");
  CHECK_EQ(Tree("<div><p>a</div>b"), "doc(html(head,body(div(p(#a)),#b)))", "div closes p");
  CHECK_EQ(Tree("<ul><li>a<li>b</ul>"), "doc(html(head,body(ul(li(#a),li(#b)))))", "li closes li");
  CHECK_EQ(Tree("<ul><li>a<ul><li>b</ul><li>c</ul>"),
           "doc(html(head,body(ul(li(#a,ul(li(#b))),li(#c)))))", "nested lists");
  CHECK_EQ(Tree("<dl><dt>a<dd>b<dt>c</dl>"),
           "doc(html(head,body(dl(dt(#a),dd(#b),dt(#c)))))", "dt and dd close each other");
  CHECK_EQ(Tree("<h1>a<h2>b</h2>"), "doc(html(head,body(h1(#a),h2(#b))))", "headings close headings");
  CHECK_EQ(Tree("<body></p>"), "doc(html(head,body(p)))", "stray </p> creates an empty p");
  CHECK_EQ(Tree("<p>a</p></p>"), "doc(html(head,body(p(#a),p)))", "second </p> creates another empty p");
  CHECK_EQ(Tree("<a href=x>1<a href=y>2"),
           "doc(html(head,body(a[href=x](#1),a[href=y](#2))))", "a closes a");
  CHECK_EQ(Tree("<button>a<button>b"), "doc(html(head,body(button(#a),button(#b))))", "button closes button");
  CHECK_EQ(Tree("<pre>\nhi</pre>"), "doc(html(head,body(pre(#hi))))", "leading newline after <pre> is dropped");
  CHECK_EQ(Tree("<textarea>\n<b>&amp;</textarea>"),
           "doc(html(head,body(textarea(#<b>&))))", "textarea is RCDATA and drops the leading newline");
  CHECK_EQ(Tree("<p ID=A id=b class='x y' data-x=1>"),
           "doc(html(head,body(p[id=A][class=x y][data-x=1])))", "attributes: first duplicate wins, order kept");
  CHECK_EQ(Tree("<DIV><SPAN>x</SPAN></DIV>"), "doc(html(head,body(div(span(#x)))))", "tag names are lowercased");
}

static void TestParserRawText() {
  CHECK_EQ(Tree("<style>a < b & c</style>"), "doc(html(head(style(#a < b & c)),body))", "style in head is RAWTEXT");
  CHECK_EQ(Tree("<script>if (a<b) x=\"</scr\"+\"ipt>\";</script>"),
           "doc(html(head(script(#if (a<b) x=\"</scr\"+\"ipt>\";)),body))", "script data with split end tag");
  CHECK_EQ(Tree("<script><!--<script></script>--></script>"),
           "doc(html(head(script(#<!--<script></script>-->)),body))", "double escaped script data");
  CHECK_EQ(Tree("<body><script>var s = '<b>';</script>"),
           "doc(html(head,body(script(#var s = '<b>';))))", "script in body");
  CHECK_EQ(Tree("<pre><plaintext><b>x"), "doc(html(head,body(pre(plaintext(#<b>x)))))", "plaintext element");
  // The tree builder keeps its insertion mode for plaintext, so the following
  // character tokens still reconstruct the active formatting elements.
  CHECK_EQ(Tree("<div><b></div><plaintext>y"),
           "doc(html(head,body(div(b),plaintext(b(#y)))))",
           "plaintext keeps the insertion mode and reconstructs formatting elements");
  CHECK_EQ(Tree("<body><style>a</b>"), "doc(html(head,body(style(#a</b>))))",
           "only the matching end tag closes a raw text element");
  CHECK_EQ(Tree(std::string_view("<p>a\0b</p>", 10)), "doc(html(head,body(p(#ab))))",
           "NUL character tokens are ignored in body");
  CHECK_EQ(Tree(std::string_view("<table>a\0b</table>", 16)), "doc(html(head,body(#ab,table)))",
           "NUL character tokens are ignored in table text");
  CHECK_EQ(Tree("<p>a<noscript><b></noscript>"), "doc(html(head,body(p(#a,noscript(#<b>)))))",
           "noscript is RAWTEXT when scripting is enabled");
}

static void TestParserFormatting() {
  CHECK_EQ(Tree("<p><b>bold <i>both</b> italic</i></p>"),
           "doc(html(head,body(p(b(#bold ,i(#both)),i(# italic)))))", "misnested formatting elements");
  CHECK_EQ(Tree("<p><b>bold</p><p>still bold</p>"),
           "doc(html(head,body(p(b(#bold)),p(b(#still bold)))))", "active formatting elements are reconstructed");
  CHECK_EQ(Tree("<b><p>x</b>y</p>"), "doc(html(head,body(b,p(b(#x),#y))))", "adoption agency with a furthest block");
  CHECK_EQ(Tree("<b class=x><p>y</b>z</p>"),
           "doc(html(head,body(b[class=x],p(b[class=x](#y),#z))))", "adoption agency keeps attributes");
  CHECK_EQ(Tree("<b>1<i>2</b>3</i>"), "doc(html(head,body(b(#1,i(#2)),i(#3))))", "b/i misnesting");
  CHECK_EQ(Tree("<a>1<p>2<a>3</a>4</p>5</a>"),
           "doc(html(head,body(a(#1),p(a(#2),a(#3),#4),#5)))", "nested a tags");
  CHECK_EQ(Tree("<a><b><i><u><s><p>x</a>y</b>z</i>w</u>v</s>u"),
           "doc(html(head,body(a(b(i(u(s)))),i(u(s)),u(s),s,p(s(u(i(a(#x),#yz),#w),#v),#u))))",
           "adoption agency with five nested formatting elements");
  CHECK_EQ(Tree("<table><b>x</b></table>"), "doc(html(head,body(b(#x),table)))", "foster parenting of elements");
  CHECK_EQ(Tree("<table>a</table>"), "doc(html(head,body(#a,table)))", "foster parenting of text");
}

static void TestParserFormPointer() {
  CHECK_EQ(Tree("<form><form>"), "doc(html(head,body(form)))",
           "a form start tag is ignored while the form pointer is set");
  CHECK_EQ(Tree("<form><div></form>x"), "doc(html(head,body(form(div(#x)))))",
           "</form> removes the form element from the stack and keeps the elements above it");
  CHECK_EQ(Tree("<table><form></table><form>"), "doc(html(head,body(table(form))))",
           "a form inside a table is inserted and popped but still sets the form pointer");
}

static void TestParserQuirksMode() {
  // The document mode decides whether a table start tag closes an open p.
  CHECK_EQ(Tree("<p>a<table>"), "doc(html(head,body(p(#a,table))))", "quirks: table does not close p");
  CHECK_EQ(Tree("<!doctype html><p>a<table>"), "doc(!doctype(html),html(head,body(p(#a),table)))",
           "no quirks: table closes p");
  CHECK_EQ(Tree("<!DOCTYPE html PUBLIC=\"-//W3C//DTD HTML 4.0 Transitional//EN\"><p>a<table>"),
           "doc(!doctype(html),html(head,body(p(#a,table))))", "HTML 4.0 Transitional is quirks");
  CHECK_EQ(Tree("<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\"><p>a<table>"),
           "doc(!doctype(html),html(head,body(p(#a,table))))",
           "HTML 4.01 Transitional without a system identifier is quirks");
  CHECK_EQ(Tree("<!DOCTYPE html bogus><p>a<table>"),
           "doc(!doctype(html),html(head,body(p(#a,table))))", "a force-quirks doctype");
  CHECK_EQ(Tree("<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\" "
               "\"http://www.w3.org/TR/html4/loose.dtd\"><p>a<table>"),
           "doc(!doctype(html),html(head,body(p(#a),table)))",
           "HTML 4.01 Transitional with a system identifier is limited quirks");
  CHECK_EQ(Tree("<!DOCTYPE HTML PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\"><p>a<table>"),
           "doc(!doctype(html),html(head,body(p(#a),table)))", "XHTML 1.0 Transitional is limited quirks");

  ParseResult no_quirks = ParseDocument("<!doctype html>");
  CHECK(no_quirks.document->quirks_mode() == QuirksMode::kNoQuirks, "html doctype: no quirks mode");
  ParseResult limited = ParseDocument("<!DOCTYPE HTML PUBLIC \"-//W3C//DTD XHTML 1.0 Frameset//EN\">");
  CHECK(limited.document->quirks_mode() == QuirksMode::kLimitedQuirks, "XHTML 1.0 Frameset: limited quirks");
  ParseResult quirks = ParseDocument("<p>");
  CHECK(quirks.document->quirks_mode() == QuirksMode::kQuirks, "missing doctype: quirks mode");
  ParseResult wrong_name = ParseDocument("<!DOCTYPE svg>");
  CHECK(wrong_name.document->quirks_mode() == QuirksMode::kQuirks, "non-html doctype name: quirks mode");
  std::unique_ptr<Node> clone(quirks.document->CloneNode(true));
  CHECK(clone->type() == NodeType::kDocument &&
            static_cast<Document*>(clone.get())->quirks_mode() == QuirksMode::kQuirks,
        "a cloned document keeps its mode");
}

static void TestParserTablesAndSelect() {
  CHECK_EQ(Tree("<table><tr><td>a<td>b</table>"),
           "doc(html(head,body(table(tbody(tr(td(#a),td(#b)))))))", "implicit tbody and cell closing");
  CHECK_EQ(Tree("<table><thead><tr><th>h</th></tr></thead><tbody><tr><td>d</td></tr></tbody></table>"),
           "doc(html(head,body(table(thead(tr(th(#h))),tbody(tr(td(#d)))))))", "explicit table sections");
  CHECK_EQ(Tree("<table><caption>c</caption><colgroup><col><col></colgroup></table>"),
           "doc(html(head,body(table(caption(#c),colgroup(col,col)))))", "caption and colgroup");
  CHECK_EQ(Tree("<table><tr><td>a</td></tr><tr><td>b</td></tr></table>"),
           "doc(html(head,body(table(tbody(tr(td(#a)),tr(td(#b)))))))", "explicit end tags");
  CHECK_EQ(Tree("<table><td>a</table>"), "doc(html(head,body(table(tbody(tr(td(#a)))))))",
           "td without tr creates tr and tbody");
  CHECK_EQ(Tree("<table><p>x</p></table>"), "doc(html(head,body(p(#x),table)))", "non-table content is foster parented");
  CHECK_EQ(Tree("<select><option>a<option>b</select>"),
           "doc(html(head,body(select(option(#a),option(#b)))))", "option closes option");
  CHECK_EQ(Tree("<select><option>a<optgroup><option>b</select>"),
           "doc(html(head,body(select(option(#a),optgroup(option(#b))))))", "optgroup in select");
  CHECK_EQ(Tree("<table><tr><td><select><option>x</select></td></tr></table>"),
           "doc(html(head,body(table(tbody(tr(td(select(option(#x)))))))))", "select inside a table cell");
  // The current standard has no "in select" insertion mode: select content is
  // handled by the "in body" rules.
  CHECK_EQ(Tree("<select><table>"), "doc(html(head,body(select(table))))",
           "table inside select is inserted");
  CHECK_EQ(Tree("<select><table><tr><td>a"),
           "doc(html(head,body(select(table(tbody(tr(td(#a))))))))", "table rows inside select");
  CHECK_EQ(Tree("<select><option><table>"), "doc(html(head,body(select(option(table)))))",
           "table inside an option");
  CHECK_EQ(Tree("<select><script>a</script>"), "doc(html(head,body(select(script(#a)))))",
           "script inside select follows the in head rules");
  CHECK_EQ(Tree("<select><div>x</div></select>"), "doc(html(head,body(select(div(#x)))))",
           "other elements inside select are inserted");
  CHECK_EQ(Tree("<select><input>"), "doc(html(head,body(select,input)))",
           "input closes the open select");
  CHECK_EQ(Tree("<select><select>"), "doc(html(head,body(select)))",
           "a nested select start tag closes the open select");
  CHECK_EQ(Tree("<select><hr><option>a"), "doc(html(head,body(select(hr,option(#a)))))",
           "hr inside select closes an open option");
  CHECK_EQ(Tree("<select></select></select>"), "doc(html(head,body(select)))",
           "a second </select> is ignored");
  CHECK_EQ(Tree("<select><caption>"), "doc(html(head,body(select)))",
           "table start tags that are ignored in body stay ignored in select");
  CHECK_EQ(Tree("<select><optgroup><option>a<optgroup><option>b"),
           "doc(html(head,body(select(optgroup(option(#a)),optgroup(option(#b))))))",
           "a second optgroup closes the open option and optgroup");
  CHECK_EQ(Tree("<select><optgroup><option>a<option>b"),
           "doc(html(head,body(select(optgroup(option(#a),option(#b))))))",
           "an option closes an open option but not the optgroup");
  CHECK_EQ(Tree("<select><option>a<optgroup>b</optgroup>c"),
           "doc(html(head,body(select(option(#a),optgroup(#b),#c))))", "option and optgroup in select");
  // Stray table end tags are parse errors and are ignored.
  CHECK_EQ(Tree("<table></td>x"), "doc(html(head,body(#x,table)))", "a stray </td> in a table is ignored");
  CHECK_EQ(Tree("<table><tr></td>x"), "doc(html(head,body(#x,table(tbody(tr)))))",
           "a stray </td> in a row is ignored");
  // Section end tags in a row need an element with the same tag name in table
  // scope; a matching end tag then closes the row and the section.
  CHECK_EQ(Tree("<table><tfoot><tr><td>a</td></tbody><td>b"),
           "doc(html(head,body(table(tfoot(tr(td(#a),td(#b)))))))",
           "a section end tag with another section in scope is ignored in a row");
  CHECK_EQ(Tree("<table><tbody><tr><td>a</td></tr></tbody><tr><td>b"),
           "doc(html(head,body(table(tbody(tr(td(#a))),tbody(tr(td(#b)))))))",
           "a matching section end tag closes the row and the section");
  CHECK_EQ(Tree("<table><tfoot><tr><td>a</td></tfoot><tr><td>b"),
           "doc(html(head,body(table(tfoot(tr(td(#a))),tbody(tr(td(#b)))))))",
           "a matching section end tag closes the row and the section (tfoot)");
  // In a column group everything that is not whitespace, a comment, <col>,
  // </colgroup>, </col> or a template token leaves the group first.
  CHECK_EQ(Tree("<table><colgroup></html><tr><td>a"),
           "doc(html(head,body(table(colgroup,tbody(tr(td(#a)))))))",
           "an end tag in a column group leaves the group and is retried in table");
}

static void TestParserLimits() {
  std::string html;
  for (int i = 0; i < 600; ++i) html += "<div>";
  html += "deep";
  for (int i = 0; i < 600; ++i) html += "</div>";
  ParseResult result = ParseDocument(html);
  CHECK(result.document->GetElementsByTagName("div").size() == 510, "open element depth is capped at 512");
  CHECK(HasError(result, "maximum-element-depth-exceeded"), "depth limit reports a parse error");
  CHECK(result.document->body() != nullptr && TextContent(result.document->body()) == "deep",
        "text after the depth limit still lands in the document");
  // A wide document must not be quadratic or crash.
  std::string wide = "<body>";
  for (int i = 0; i < 20000; ++i) wide += "<span>x</span>";
  ParseResult wide_result = ParseDocument(wide);
  CHECK(wide_result.document->GetElementsByTagName("span").size() == 20000, "20k sibling elements parse");
}

static void TestSerializer() {
  CHECK_EQ(SerializeHtml(*ParseDocument("<p title=\"a&quot;b&amp;c\">x &lt; y &nbsp; z</p><br>").document),
           "<html><head></head><body><p title=\"a&quot;b&amp;c\">x &lt; y &nbsp; z</p><br></body></html>",
           "text and attribute escaping, void elements");
  CHECK_EQ(SerializeHtml(*ParseDocument("<script>a<b && c</script><style>p > q</style>").document),
           "<html><head><script>a<b && c</script><style>p > q</style></head><body></body></html>",
           "raw text elements are not escaped");
  CHECK_EQ(SerializeHtml(*ParseDocument("<!doctype html><!-- c --><p>").document),
           "<!DOCTYPE html><!-- c --><html><head></head><body><p></p></body></html>",
           "doctype and comments");
  CHECK(IsVoidElement("br") && IsVoidElement("img") && !IsVoidElement("p"), "void element predicate");
  CHECK(IsRawTextElement("script") && IsRawTextElement("style") && !IsRawTextElement("div"),
        "raw text element predicate");
  // Round trip: parse -> serialize -> parse -> serialize is stable.
  const char* samples[] = {
      "<!doctype html><html lang=ar><head><title>t &amp; u</title></head><body><p>a<b>b</p><ul><li>x</ul></body></html>",
      "<table><tr><td>a<td>b</table>",
      "<p><b>bold <i>both</b> italic</i></p>",
      "<div><script>if (a < b) {}</script><style>x & y</style><textarea>&lt;tag&gt;</textarea></div>",
      "<select><option>1<option>2</select><br><img src='a.png' alt='\"quoted\"'>",
  };
  for (const char* sample : samples) {
    const std::string once = SerializeHtml(*ParseDocument(sample).document);
    const std::string twice = SerializeHtml(*ParseDocument(once).document);
    CHECK_EQ(twice, once, "serialization is idempotent after a parse round trip");
  }
}

// -------------------------------------------------------------------- DOM

static void TestDomMutation() {
  Document document;
  auto html = std::make_unique<Element>("html");
  Element* html_element = html.get();
  document.AppendChild(std::move(html));
  auto body = std::make_unique<Element>("body");
  Element* body_element = body.get();
  html_element->AppendChild(std::move(body));
  auto p = std::make_unique<Element>("p");
  Element* p_element = p.get();
  p->SetAttribute("id", "first");
  p->SetAttribute("class", "a b");
  body_element->AppendChild(std::move(p));
  p_element->AppendChild(std::make_unique<Text>("hello"));

  CHECK(document.owner_document() == &document, "document owns itself");
  CHECK(html_element->owner_document() == &document && p_element->owner_document() == &document,
        "owner document propagates to descendants");
  CHECK(p_element->parent() == body_element && p_element->previous_sibling() == nullptr,
        "parent and sibling links");
  CHECK(p_element->id() == "first" && p_element->HasClass("a") && p_element->HasClass("b") &&
            !p_element->HasClass("c"),
        "id and class helpers");
  CHECK(p_element->GetAttribute("missing") == nullptr && p_element->HasAttribute("class"),
        "attribute lookup");
  p_element->SetAttribute("id", "second");
  CHECK(p_element->attributes().size() == 2 && p_element->id() == "second", "SetAttribute replaces");
  CHECK(p_element->RemoveAttribute("class") && !p_element->RemoveAttribute("class"),
        "RemoveAttribute reports whether it removed anything");

  auto span = std::make_unique<Element>("span");
  Element* span_element = span.get();
  body_element->InsertBefore(std::move(span), p_element);
  CHECK(body_element->first_child() == span_element && span_element->next_sibling() == p_element,
        "InsertBefore places the node before the reference");
  CHECK(body_element->InsertBefore(std::make_unique<Element>("i"), nullptr) != nullptr,
        "InsertBefore with null reference appends");
  CHECK(body_element->InsertBefore(std::make_unique<Element>("i"), html_element) == nullptr,
        "InsertBefore rejects a reference that is not a child");
  CHECK(html_element->AppendChild(std::make_unique<Element>("head")) != nullptr, "append works");

  std::unique_ptr<Node> detached = span_element->Detach();
  CHECK(detached.get() == span_element && span_element->parent() == nullptr &&
            body_element->first_child() == p_element,
        "Detach returns ownership and unlinks the node");
  // A detached node keeps its own subtree and can be re-attached elsewhere.
  span_element->AppendChild(std::make_unique<Text>("x"));
  CHECK(p_element->AppendChild(std::move(detached)) == span_element &&
            span_element->owner_document() == &document,
        "re-attaching a detached subtree updates the owner document");
  CHECK(span_element->next_sibling() == nullptr, "re-attached node is the last child");

  std::unique_ptr<Node> clone = std::unique_ptr<Node>(p_element->CloneNode(true));
  CHECK(clone->type() == NodeType::kElement && clone->children().size() == 2,
        "deep clone copies children");
  CHECK(static_cast<Element*>(clone.get())->id() == "second", "deep clone copies attributes");
  std::unique_ptr<Node> shallow = std::unique_ptr<Node>(p_element->CloneNode(false));
  CHECK(shallow->children().empty(), "shallow clone has no children");
  CHECK(clone->owner_document() == nullptr, "a clone is not attached to a document");

  CHECK(document.GetElementById("second") == p_element, "GetElementById");
  CHECK(document.GetElementsByTagName("span").size() == 1, "GetElementsByTagName");
  CHECK(document.GetElementsByTagName("*").size() == 6, "GetElementsByTagName(*) counts all elements");
  CHECK(TextContent(body_element) == "hellox", "TextContent concatenates descendants");
  CHECK(body_element->RemoveChild(p_element) != nullptr && p_element->parent() == nullptr,
        "RemoveChild returns ownership");
  body_element->RemoveAllChildren();
  CHECK(!body_element->has_children(), "RemoveAllChildren empties the node");
}

// ---------------------------------------------------------- real document

static void TestHelloHtml() {
  const char* path = std::getenv("ULTRA_HELLO_HTML");
  const std::string html = ReadFile(path != nullptr ? path : "apps/hello-html/index.html");
  if (html.empty()) {
    std::fprintf(stderr, "FAIL: apps/hello-html/index.html not found (run from the repository root)\n");
    ++g_fail;
    return;
  }
  ParseResult result = ParseDocument(html);
  const Document& document = *result.document;
  CHECK(result.errors.empty(), "hello-html parses without parse errors");
  CHECK(document.document_element() != nullptr &&
            *document.document_element()->GetAttribute("lang") == "ar" &&
            *document.document_element()->GetAttribute("dir") == "rtl",
        "html[lang=ar][dir=rtl]");
  const Element* head = document.head();
  CHECK(head != nullptr && head->children().size() == 13 && CountChildElements(head, "title") == 1 &&
            CountChildElements(head, "meta") == 3 && CountChildElements(head, "link") == 2,
        "head has title, three meta and two link elements plus seven whitespace text nodes");
  CHECK(document.body() != nullptr, "body exists");
  const Element* title = nullptr;
  if (head != nullptr) {
    for (const std::unique_ptr<Node>& child : head->children()) {
      if (child->type() == NodeType::kElement &&
          static_cast<const Element*>(child.get())->tag_name() == "title") {
        title = static_cast<const Element*>(child.get());
      }
    }
  }
  CHECK(title != nullptr && TextContent(title) == "Ultra — hello-html", "title text");
  CHECK(document.GetElementsByTagName("section").size() == 5, "five sections");
  CHECK(document.GetElementsByTagName("article").size() == 6, "six feature cards");
  CHECK(document.GetElementsByTagName("img").size() == 2, "two images");
  CHECK(document.GetElementsByTagName("a").size() == 4, "four navigation links");
  CHECK(document.GetElementsByTagName("output").size() == 3, "three output elements");
  CHECK(document.GetElementsByTagName("canvas").size() == 1, "one canvas");
  for (const char* id : {"about", "features", "counter", "notes", "anim", "theme-toggle", "count",
                         "note-form", "note-list", "orbit", "clock", "viewport-size"}) {
    CHECK(document.GetElementById(id) != nullptr, id);
  }
  Element* root = document.GetElementById("about");
  CHECK(root != nullptr && root->parent() != nullptr &&
            static_cast<Element*>(root->parent())->tag_name() == "main",
        "#about is a section inside main");
  bool found_script = false;
  for (Element* element : document.GetElementsByTagName("script")) {
    if (element->GetAttribute("src") != nullptr && *element->GetAttribute("src") == "js/app.js" &&
        element->HasAttribute("defer")) {
      found_script = true;
    }
  }
  CHECK(found_script, "deferred external script is present");
  CHECK(TextContent(document.body()).find("requestAnimationFrame") != std::string::npos,
        "body text contains the animation heading");
  CHECK(TextContent(document.body()).find("ملاحظات") != std::string::npos, "Arabic body text is preserved");

  const std::string serialized = SerializeHtml(document);
  const std::string reparsed = SerializeHtml(*ParseDocument(serialized).document);
  CHECK_EQ(reparsed, serialized, "hello-html round trip is stable");
  ParseResult second = ParseDocument(serialized);
  CHECK(second.document->GetElementsByTagName("section").size() == 5 &&
            second.document->GetElementsByTagName("article").size() == 6,
        "re-parsed document keeps its structure");
}

int main() {
  TestTokenizerBasics();
  TestTokenizerTagOpenEdgeCases();
  TestTokenizerCommentsAndDoctype();
  TestTokenizerCharacterReferences();
  TestTokenizerTextModes();
  TestUtf8();
  TestParserDocumentStructure();
  TestParserElements();
  TestParserRawText();
  TestParserFormatting();
  TestParserFormPointer();
  TestParserQuirksMode();
  TestParserTablesAndSelect();
  TestParserLimits();
  TestSerializer();
  TestDomMutation();
  TestHelloHtml();
  std::printf("engine_html_tests: checks=%d failed=%d\n", g_checks, g_fail);
  return g_fail == 0 ? 0 : 1;
}
