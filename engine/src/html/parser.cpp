#include "ultra/engine/html/parser.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "ascii.hpp"

namespace ultra::engine::html {

namespace {

bool IsOneOf(std::string_view value, std::initializer_list<std::string_view> candidates) {
  for (std::string_view candidate : candidates) {
    if (value == candidate) return true;
  }
  return false;
}

bool IsFormattingElement(std::string_view name) {
  return IsOneOf(name, {"a", "b", "big", "code", "em", "font", "i", "nobr", "s", "small", "strike",
                        "strong", "tt", "u"});
}

bool IsHeading(std::string_view name) {
  return IsOneOf(name, {"h1", "h2", "h3", "h4", "h5", "h6"});
}

// ASCII case-insensitive comparison: both sides are lowercased before comparing,
// so the patterns may be written in their canonical mixed case.
bool EqualsIgnoreCase(std::string_view value, std::string_view other) {
  if (value.size() != other.size()) return false;
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (ToAsciiLower(static_cast<unsigned char>(value[i])) !=
        ToAsciiLower(static_cast<unsigned char>(other[i]))) {
      return false;
    }
  }
  return true;
}

bool StartsWithIgnoreCase(std::string_view value, std::string_view prefix) {
  return value.size() >= prefix.size() &&
         EqualsIgnoreCase(value.substr(0, prefix.size()), prefix);
}

// "Special" category (WHATWG HTML Standard §13.2.4.2): the HTML names plus the
// MathML and SVG elements the standard lists.
bool IsSpecialHtmlName(std::string_view name) {
  return IsOneOf(name, {"address", "applet", "area", "article", "aside", "base", "basefont", "bgsound",
                        "blockquote", "body", "br", "button", "caption", "center", "col", "colgroup",
                        "dd", "details", "dir", "div", "dl", "dt", "embed", "fieldset", "figcaption",
                        "figure", "footer", "form", "frame", "frameset", "h1", "h2", "h3", "h4", "h5",
                        "h6", "head", "header", "hgroup", "hr", "html", "iframe", "img", "input",
                        "keygen", "li", "link", "listing", "main", "marquee", "menu", "meta", "nav",
                        "noembed", "noframes", "noscript", "object", "ol", "p", "param", "plaintext",
                        "pre", "script", "search", "section", "select", "source", "style", "summary",
                        "table", "tbody", "td", "template", "textarea", "tfoot", "th", "thead", "title",
                        "tr", "track", "ul", "wbr", "xmp"});
}

bool IsHtmlElementNamed(const Element* element, std::string_view name) {
  return element != nullptr && element->IsHtmlElement() && element->tag_name() == name;
}

bool IsHtmlElementOneOf(const Element* element, std::initializer_list<std::string_view> names) {
  return element != nullptr && element->IsHtmlElement() && IsOneOf(element->tag_name(), names);
}

bool IsSpecialElement(const Element* element) {
  if (element == nullptr) return false;
  switch (element->namespace_uri()) {
    case Namespace::kHtml:
      return IsSpecialHtmlName(element->tag_name());
    case Namespace::kMathML:
      return IsOneOf(element->tag_name(), {"mi", "mo", "mn", "ms", "mtext", "annotation-xml"});
    case Namespace::kSvg:
      return IsOneOf(element->tag_name(), {"foreignObject", "desc", "title"});
  }
  return false;
}

// A node is a MathML text integration point if it is a MathML mi, mo, mn, ms
// or mtext element (WHATWG HTML Standard §13.2.6 "tree construction dispatcher").
bool IsMathmlTextIntegrationPoint(const Element* element) {
  return element != nullptr && element->IsMathMlElement() &&
         IsOneOf(element->tag_name(), {"mi", "mo", "mn", "ms", "mtext"});
}

// A node is an HTML integration point if it is a MathML annotation-xml element
// whose encoding attribute is text/html or application/xhtml+xml, or an SVG
// foreignObject, desc or title element.
bool IsHtmlIntegrationPoint(const Element* element) {
  if (element == nullptr) return false;
  if (element->IsMathMlElement() && element->tag_name() == "annotation-xml") {
    const std::string* encoding = element->GetAttribute("encoding");
    return encoding != nullptr && (EqualsIgnoreCase(*encoding, "text/html") ||
                                   EqualsIgnoreCase(*encoding, "application/xhtml+xml"));
  }
  return element->IsSvgElement() && IsOneOf(element->tag_name(), {"foreignObject", "desc", "title"});
}

// The element types that bound "has an element in scope" (HTML Standard
// §13.2.4.2). Select is a boundary since the "in select" modes were removed.
bool IsDefaultScopeBoundary(const Element* element) {
  if (element == nullptr) return false;
  switch (element->namespace_uri()) {
    case Namespace::kHtml:
      return IsOneOf(element->tag_name(), {"applet", "caption", "html", "table", "td", "th", "marquee",
                                           "object", "select", "template"});
    case Namespace::kMathML:
      return IsOneOf(element->tag_name(), {"mi", "mo", "mn", "ms", "mtext", "annotation-xml"});
    case Namespace::kSvg:
      return IsOneOf(element->tag_name(), {"foreignObject", "desc", "title"});
  }
  return false;
}

bool IsTableContextName(std::string_view name) {
  return IsOneOf(name, {"table", "tbody", "tfoot", "thead", "tr"});
}

bool IsTableContext(const Element* element) {
  return element != nullptr && element->IsHtmlElement() && IsTableContextName(element->tag_name());
}

std::string ToAsciiLowerString(std::string_view value) {
  std::string out(value);
  for (char& c : out) c = static_cast<char>(ToAsciiLower(static_cast<unsigned char>(c)));
  return out;
}

struct NameMapping {
  std::string_view from;
  std::string_view to;
};

// SVG element names whose canonical case differs from the lowercased token
// (WHATWG HTML Standard §13.2.6.5, "any other start tag").
constexpr NameMapping kSvgTagNames[] = {
    {"altglyph", "altGlyph"},
    {"altglyphdef", "altGlyphDef"},
    {"altglyphitem", "altGlyphItem"},
    {"animatecolor", "animateColor"},
    {"animatemotion", "animateMotion"},
    {"animatetransform", "animateTransform"},
    {"clippath", "clipPath"},
    {"feblend", "feBlend"},
    {"fecolormatrix", "feColorMatrix"},
    {"fecomponenttransfer", "feComponentTransfer"},
    {"fecomposite", "feComposite"},
    {"feconvolvematrix", "feConvolveMatrix"},
    {"fediffuselighting", "feDiffuseLighting"},
    {"fedisplacementmap", "feDisplacementMap"},
    {"fedistantlight", "feDistantLight"},
    {"fedropshadow", "feDropShadow"},
    {"feflood", "feFlood"},
    {"fefunca", "feFuncA"},
    {"fefuncb", "feFuncB"},
    {"fefuncg", "feFuncG"},
    {"fefuncr", "feFuncR"},
    {"fegaussianblur", "feGaussianBlur"},
    {"feimage", "feImage"},
    {"femerge", "feMerge"},
    {"femergenode", "feMergeNode"},
    {"femorphology", "feMorphology"},
    {"feoffset", "feOffset"},
    {"fepointlight", "fePointLight"},
    {"fespecularlighting", "feSpecularLighting"},
    {"fespotlight", "feSpotLight"},
    {"fetile", "feTile"},
    {"feturbulence", "feTurbulence"},
    {"foreignobject", "foreignObject"},
    {"glyphref", "glyphRef"},
    {"lineargradient", "linearGradient"},
    {"radialgradient", "radialGradient"},
    {"textpath", "textPath"},
};

// SVG attribute names whose canonical case differs from the lowercased token
// (WHATWG HTML Standard §13.2.6.5, "adjust SVG attributes").
constexpr NameMapping kSvgAttributeNames[] = {
    {"attributename", "attributeName"},
    {"attributetype", "attributeType"},
    {"basefrequency", "baseFrequency"},
    {"baseprofile", "baseProfile"},
    {"calcmode", "calcMode"},
    {"clippathunits", "clipPathUnits"},
    {"diffuseconstant", "diffuseConstant"},
    {"edgemode", "edgeMode"},
    {"filterunits", "filterUnits"},
    {"glyphref", "glyphRef"},
    {"gradienttransform", "gradientTransform"},
    {"gradientunits", "gradientUnits"},
    {"kernelmatrix", "kernelMatrix"},
    {"kernelunitlength", "kernelUnitLength"},
    {"keypoints", "keyPoints"},
    {"keysplines", "keySplines"},
    {"keytimes", "keyTimes"},
    {"lengthadjust", "lengthAdjust"},
    {"limitingconeangle", "limitingConeAngle"},
    {"markerheight", "markerHeight"},
    {"markerunits", "markerUnits"},
    {"markerwidth", "markerWidth"},
    {"maskcontentunits", "maskContentUnits"},
    {"maskunits", "maskUnits"},
    {"numoctaves", "numOctaves"},
    {"pathlength", "pathLength"},
    {"patterncontentunits", "patternContentUnits"},
    {"patterntransform", "patternTransform"},
    {"patternunits", "patternUnits"},
    {"pointsatx", "pointsAtX"},
    {"pointsaty", "pointsAtY"},
    {"pointsatz", "pointsAtZ"},
    {"preservealpha", "preserveAlpha"},
    {"preserveaspectratio", "preserveAspectRatio"},
    {"primitiveunits", "primitiveUnits"},
    {"refx", "refX"},
    {"refy", "refY"},
    {"repeatcount", "repeatCount"},
    {"repeatdur", "repeatDur"},
    {"requiredextensions", "requiredExtensions"},
    {"requiredfeatures", "requiredFeatures"},
    {"specularconstant", "specularConstant"},
    {"specularexponent", "specularExponent"},
    {"spreadmethod", "spreadMethod"},
    {"startoffset", "startOffset"},
    {"stddeviation", "stdDeviation"},
    {"stitchtiles", "stitchTiles"},
    {"surfacescale", "surfaceScale"},
    {"systemlanguage", "systemLanguage"},
    {"tablevalues", "tableValues"},
    {"targetx", "targetX"},
    {"targety", "targetY"},
    {"textlength", "textLength"},
    {"viewbox", "viewBox"},
    {"viewtarget", "viewTarget"},
    {"xchannelselector", "xChannelSelector"},
    {"ychannelselector", "yChannelSelector"},
    {"zoomandpan", "zoomAndPan"},
};

void AdjustSvgTagName(Token* token) {
  for (const NameMapping& mapping : kSvgTagNames) {
    if (token->name == mapping.from) {
      token->name = std::string(mapping.to);
      return;
    }
  }
}

void AdjustSvgAttributes(Token* token) {
  for (Attribute& attribute : token->attributes) {
    for (const NameMapping& mapping : kSvgAttributeNames) {
      if (attribute.name == mapping.from) {
        attribute.name = std::string(mapping.to);
        break;
      }
    }
  }
}

void AdjustMathmlAttributes(Token* token) {
  for (Attribute& attribute : token->attributes) {
    if (attribute.name == "definitionurl") attribute.name = "definitionURL";
  }
}

// "Adjust foreign attributes": xlink:*, xml:*, xmlns and xmlns:xlink become
// namespaced attributes (WHATWG HTML Standard §13.2.6.5).
void AdjustForeignAttributes(Token* token) {
  for (Attribute& attribute : token->attributes) {
    if (attribute.name == "xlink:actuate" || attribute.name == "xlink:arcrole" ||
        attribute.name == "xlink:href" || attribute.name == "xlink:role" ||
        attribute.name == "xlink:show" || attribute.name == "xlink:title" ||
        attribute.name == "xlink:type") {
      attribute.prefix = "xlink";
      attribute.name = attribute.name.substr(6);
      attribute.ns = AttributeNamespace::kXLink;
    } else if (attribute.name == "xml:lang" || attribute.name == "xml:space") {
      attribute.prefix = "xml";
      attribute.name = attribute.name.substr(4);
      attribute.ns = AttributeNamespace::kXml;
    } else if (attribute.name == "xmlns") {
      attribute.prefix.clear();
      attribute.ns = AttributeNamespace::kXmlns;
    } else if (attribute.name == "xmlns:xlink") {
      attribute.prefix = "xmlns";
      attribute.name = "xlink";
      attribute.ns = AttributeNamespace::kXmlns;
    }
  }
}

// Document mode for a DOCTYPE token (WHATWG HTML Standard, "initial" insertion
// mode). The identifiers are compared ASCII case-insensitively; a missing
// identifier is represented by an empty string, which the conditions below
// treat the same as "missing or the empty string".
QuirksMode QuirksModeForDoctype(const Token& token) {
  if (token.force_quirks) return QuirksMode::kQuirks;
  if (token.name != "html") return QuirksMode::kQuirks;  // the tokenizer lowercases the name
  const std::string& public_id = token.public_id;
  const std::string& system_id = token.system_id;
  if (EqualsIgnoreCase(public_id, "-//W3O//DTD W3 HTML Strict 3.0//EN//") ||
      EqualsIgnoreCase(public_id, "-/W3C/DTD HTML 4.0 Transitional/EN") ||
      EqualsIgnoreCase(public_id, "HTML")) {
    return QuirksMode::kQuirks;
  }
  if (EqualsIgnoreCase(system_id, "http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd")) {
    return QuirksMode::kQuirks;
  }
  static const std::string_view kQuirksPrefixes[] = {
      "+//Silmaril//dtd html Pro v0r11 19970101//",
      "-//AS//DTD HTML 3.0 asWedit + extensions//",
      "-//AdvaSoft Ltd//DTD HTML 3.0 asWedit + extensions//",
      "-//IETF//DTD HTML 2.0 Level 1//",
      "-//IETF//DTD HTML 2.0 Level 2//",
      "-//IETF//DTD HTML 2.0 Strict Level 1//",
      "-//IETF//DTD HTML 2.0 Strict Level 2//",
      "-//IETF//DTD HTML 2.0 Strict//",
      "-//IETF//DTD HTML 2.0//",
      "-//IETF//DTD HTML 2.1E//",
      "-//IETF//DTD HTML 3.0//",
      "-//IETF//DTD HTML 3.2 Final//",
      "-//IETF//DTD HTML 3.2//",
      "-//IETF//DTD HTML 3//",
      "-//IETF//DTD HTML Level 0//",
      "-//IETF//DTD HTML Level 1//",
      "-//IETF//DTD HTML Level 2//",
      "-//IETF//DTD HTML Level 3//",
      "-//IETF//DTD HTML Strict Level 0//",
      "-//IETF//DTD HTML Strict Level 1//",
      "-//IETF//DTD HTML Strict Level 2//",
      "-//IETF//DTD HTML Strict Level 3//",
      "-//IETF//DTD HTML Strict//",
      "-//IETF//DTD HTML//",
      "-//Metrius//DTD Metrius Presentational//",
      "-//Microsoft//DTD Internet Explorer 2.0 HTML Strict//",
      "-//Microsoft//DTD Internet Explorer 2.0 HTML//",
      "-//Microsoft//DTD Internet Explorer 2.0 Tables//",
      "-//Microsoft//DTD Internet Explorer 3.0 HTML Strict//",
      "-//Microsoft//DTD Internet Explorer 3.0 HTML//",
      "-//Microsoft//DTD Internet Explorer 3.0 Tables//",
      "-//Netscape Comm. Corp.//DTD HTML//",
      "-//Netscape Comm. Corp.//DTD Strict HTML//",
      "-//O'Reilly and Associates//DTD HTML 2.0//",
      "-//O'Reilly and Associates//DTD HTML Extended 1.0//",
      "-//O'Reilly and Associates//DTD HTML Extended Relaxed 1.0//",
      "-//SQ//DTD HTML 2.0 HoTMetaL + extensions//",
      "-//SoftQuad Software//DTD HoTMetaL PRO 6.0::19990601::extensions to HTML 4.0//",
      "-//SoftQuad//DTD HoTMetaL PRO 4.0::19971010::extensions to HTML 4.0//",
      "-//Spyglass//DTD HTML 2.0 Extended//",
      "-//Sun Microsystems Corp.//DTD HotJava HTML//",
      "-//Sun Microsystems Corp.//DTD HotJava Strict HTML//",
      "-//W3C//DTD HTML 3 1995-03-24//",
      "-//W3C//DTD HTML 3.2 Draft//",
      "-//W3C//DTD HTML 3.2 Final//",
      "-//W3C//DTD HTML 3.2//",
      "-//W3C//DTD HTML 3.2S Draft//",
      "-//W3C//DTD HTML 4.0 Frameset//",
      "-//W3C//DTD HTML 4.0 Transitional//",
      "-//W3C//DTD HTML Experimental 19960712//",
      "-//W3C//DTD HTML Experimental 970421//",
      "-//W3C//DTD W3 HTML//",
      "-//W3O//DTD W3 HTML 3.0//",
      "-//WebTechs//DTD Mozilla HTML 2.0//",
      "-//WebTechs//DTD Mozilla HTML//",
  };
  for (std::string_view prefix : kQuirksPrefixes) {
    if (StartsWithIgnoreCase(public_id, prefix)) return QuirksMode::kQuirks;
  }
  const bool html401_frameset_or_transitional =
      StartsWithIgnoreCase(public_id, "-//W3C//DTD HTML 4.01 Frameset//") ||
      StartsWithIgnoreCase(public_id, "-//W3C//DTD HTML 4.01 Transitional//");
  if (system_id.empty() && html401_frameset_or_transitional) return QuirksMode::kQuirks;
  if (StartsWithIgnoreCase(public_id, "-//W3C//DTD XHTML 1.0 Frameset//") ||
      StartsWithIgnoreCase(public_id, "-//W3C//DTD XHTML 1.0 Transitional//") ||
      (!system_id.empty() && html401_frameset_or_transitional)) {
    return QuirksMode::kLimitedQuirks;
  }
  return QuirksMode::kNoQuirks;
}

bool IsWhitespaceCharacterToken(const Token& token) {
  return token.type == TokenType::kCharacter && !token.data.empty() &&
         IsAsciiWhitespaceByte(token.data[0]);
}

bool IsNullCharacterToken(const Token& token) {
  return token.type == TokenType::kCharacter && token.data.size() == 1 && token.data[0] == '\0';
}

Token StartTag(std::string_view name) {
  Token token;
  token.type = TokenType::kStartTag;
  token.name = std::string(name);
  return token;
}

Token EndTag(std::string_view name) {
  Token token;
  token.type = TokenType::kEndTag;
  token.name = std::string(name);
  return token;
}

Token CharacterToken(std::string_view data) {
  Token token;
  token.type = TokenType::kCharacter;
  token.data = std::string(data);
  return token;
}

enum class Mode : std::uint8_t {
  kInitial,
  kBeforeHtml,
  kBeforeHead,
  kInHead,
  kInHeadNoscript,
  kAfterHead,
  kInBody,
  kText,
  kInTable,
  kInTableText,
  kInCaption,
  kInColumnGroup,
  kInTableBody,
  kInRow,
  kInCell,
  kInTemplate,
  kAfterBody,
  kInFrameset,
  kAfterFrameset,
  kAfterAfterBody,
  kAfterAfterFrameset,
};

enum class Scope : std::uint8_t { kDefault, kButton, kListItem, kTable };

struct InsertionLocation {
  Node* parent = nullptr;
  Node* before = nullptr;  // insert before this child (nullptr: append)
};

class TreeBuilder final : public TokenSink {
 public:
  explicit TreeBuilder(const ParseOptions& options) : options_(options) {}

  ParseResult Parse(std::string_view utf8) {
    document_ = std::make_unique<Document>();
    document_->set_scripting_enabled(options_.scripting);
    Tokenizer tokenizer(utf8, *this);
    tokenizer_ = &tokenizer;
    tokenizer.Run();
    errors_.insert(errors_.end(), tokenizer.errors().begin(), tokenizer.errors().end());
    tokenizer_ = nullptr;
    ParseResult result;
    result.document = std::move(document_);
    result.errors = std::move(errors_);
    return result;
  }

  // HTML fragment parsing algorithm (WHATWG HTML Standard §13.2.7.3).
  FragmentParseResult ParseFragment(std::string_view utf8, const Element& context) {
    document_ = std::make_unique<Document>();
    document_->set_scripting_enabled(options_.scripting);
    const Document* context_document = context.owner_document();
    if (context_document != nullptr) document_->set_quirks_mode(context_document->quirks_mode());
    fragment_context_ = &context;
    fragment_ = std::make_unique<DocumentFragment>();

    // The stack starts with a single html element; every insertion into it is
    // redirected to the fragment (insertion target redirection map).
    auto root = std::make_unique<Element>("html");
    root_element_ = root.get();
    document_->AppendChild(std::move(root));
    open_.push_back(root_element_);

    // "Set the state of parser's tokenization stage as follows, switching on
    // contextElement": only HTML elements select a text state, so an SVG title
    // or script context leaves the tokenizer in the data state.
    TokenizerState state = TokenizerState::kData;
    const std::string& name = context.tag_name();
    if (context.IsHtmlElement()) {
      if (name == "title" || name == "textarea") {
        state = TokenizerState::kRCDATA;
      } else if (IsOneOf(name, {"style", "xmp", "iframe", "noembed", "noframes"})) {
        state = TokenizerState::kRAWTEXT;
      } else if (name == "script") {
        state = TokenizerState::kScriptData;
      } else if (name == "noscript") {
        state = options_.scripting ? TokenizerState::kRAWTEXT : TokenizerState::kData;
      } else if (name == "plaintext") {
        state = TokenizerState::kPlaintext;
      }
    }

    if (IsHtmlElementNamed(&context, "template")) template_modes_.push_back(Mode::kInTemplate);
    ResetInsertionMode();
    for (const Node* node = &context; node != nullptr; node = node->parent()) {
      if (node->type() == NodeType::kElement && IsHtmlElementNamed(static_cast<const Element*>(node), "form")) {
        form_ = const_cast<Element*>(static_cast<const Element*>(node));
        break;
      }
    }

    Tokenizer tokenizer(utf8, *this);
    tokenizer_ = &tokenizer;
    if (state != TokenizerState::kData) tokenizer.SetState(state);
    tokenizer.Run();
    errors_.insert(errors_.end(), tokenizer.errors().begin(), tokenizer.errors().end());
    tokenizer_ = nullptr;

    // Adopt the fragment into the context element's node document.
    fragment_->AdoptInto(context.owner_document());
    FragmentParseResult result;
    result.fragment = std::move(fragment_);
    result.errors = std::move(errors_);
    return result;
  }

 private:
  struct FormattingEntry {
    Element* element = nullptr;  // nullptr marks a scope marker
    Token token;                 // token that created the element (for reconstruction)
  };

  // --- TokenSink ---
  void Emit(Token&& token) override {
    if (ignore_next_newline_) {
      ignore_next_newline_ = false;
      if (token.type == TokenType::kCharacter && token.data == "\n") return;
    }
    Dispatch(token);
  }

  // CDATA sections are recognized only when the adjusted current node is not
  // an element in the HTML namespace.
  bool IsAdjustedCurrentNodeForeign() const override {
    const Element* node = AdjustedCurrentNode();
    return node != nullptr && !node->IsHtmlElement();
  }

  void Dispatch(const Token& token) {
    bool force_html = false;
    for (int guard = 0; guard < 32; ++guard) {
      const bool handled = force_html ? HandleHtml(token) : Handle(token);
      if (handled) return;
      // A handler that returned false asks for the token to be reprocessed.
      // The foreign content rules can additionally require the HTML rules for
      // that reprocessing even when the dispatcher would choose foreign again.
      force_html = force_html_next_;
      force_html_next_ = false;
    }
    Error("tree-construction-reprocessing-limit");
  }

  // Tree construction dispatcher (WHATWG HTML Standard §13.2.6).
  bool Handle(const Token& token) {
    if (UsesHtmlRules(token)) return HandleHtml(token);
    return HandleForeign(token);
  }

  bool UsesHtmlRules(const Token& token) const {
    if (open_.empty()) return true;
    const Element* node = AdjustedCurrentNode();
    if (node == nullptr || node->IsHtmlElement()) return true;
    if (token.type == TokenType::kEndOfFile) return true;
    const bool start_tag = token.type == TokenType::kStartTag;
    const bool character = token.type == TokenType::kCharacter;
    if (IsMathmlTextIntegrationPoint(node)) {
      if (start_tag && token.name != "mglyph" && token.name != "malignmark") return true;
      if (character) return true;
    }
    if (start_tag && token.name == "svg" && node->IsMathMlElement() &&
        node->tag_name() == "annotation-xml") {
      return true;
    }
    if (IsHtmlIntegrationPoint(node) && (start_tag || character)) return true;
    return false;
  }

  // The adjusted current node is the fragment context element when the stack
  // holds exactly one element, otherwise the current node.
  const Element* AdjustedCurrentNode() const {
    if (fragment_context_ != nullptr && open_.size() == 1) return fragment_context_;
    return CurrentNode();
  }

  bool HandleHtml(const Token& token) {
    switch (mode_) {
      case Mode::kInitial: return HandleInitial(token);
      case Mode::kBeforeHtml: return HandleBeforeHtml(token);
      case Mode::kBeforeHead: return HandleBeforeHead(token);
      case Mode::kInHead: return HandleInHead(token);
      case Mode::kInHeadNoscript: return HandleInHeadNoscript(token);
      case Mode::kAfterHead: return HandleAfterHead(token);
      case Mode::kInBody: return HandleInBody(token);
      case Mode::kText: return HandleText(token);
      case Mode::kInTable: return HandleInTable(token);
      case Mode::kInTableText: return HandleInTableText(token);
      case Mode::kInCaption: return HandleInCaption(token);
      case Mode::kInColumnGroup: return HandleInColumnGroup(token);
      case Mode::kInTableBody: return HandleInTableBody(token);
      case Mode::kInRow: return HandleInRow(token);
      case Mode::kInCell: return HandleInCell(token);
      case Mode::kInTemplate: return HandleInTemplate(token);
      case Mode::kAfterBody: return HandleAfterBody(token);
      case Mode::kInFrameset: return HandleInFrameset(token);
      case Mode::kAfterFrameset: return HandleAfterFrameset(token);
      case Mode::kAfterAfterBody: return HandleAfterAfterBody(token);
      case Mode::kAfterAfterFrameset: return HandleAfterAfterFrameset(token);
    }
    return true;
  }

  // The rules for parsing tokens in foreign content (WHATWG HTML Standard
  // §13.2.6.5). They are not an insertion mode: mode_ is left unchanged.
  bool HandleForeign(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsNullCharacterToken(token)) {
          Error("unexpected-null-character");
          InsertCharacter("\xEF\xBF\xBD");  // U+FFFD REPLACEMENT CHARACTER
          return true;
        }
        InsertCharacter(token.data);
        if (!IsWhitespaceCharacterToken(token)) frameset_ok_ = false;
        return true;
      case TokenType::kComment:
        InsertComment(token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag:
        return HandleForeignStartTag(token);
      case TokenType::kEndTag:
        return HandleForeignEndTag(token);
      case TokenType::kEndOfFile:
        return HandleHtml(token);  // the dispatcher never sends EOF here
    }
    return true;
  }

  bool HandleForeignStartTag(const Token& token) {
    const std::string& name = token.name;
    const bool font_with_legacy_attributes =
        name == "font" && (FindAttribute(token, "color") != nullptr ||
                           FindAttribute(token, "face") != nullptr ||
                           FindAttribute(token, "size") != nullptr);
    if (IsOneOf(name, {"b", "big", "blockquote", "body", "br", "center", "code", "dd", "div", "dl",
                       "dt", "em", "embed", "h1", "h2", "h3", "h4", "h5", "h6", "head", "hr", "i",
                       "img", "li", "listing", "menu", "meta", "nobr", "ol", "p", "pre", "ruby", "s",
                       "small", "span", "strong", "strike", "sub", "sup", "table", "tt", "u", "ul",
                       "var"}) ||
        font_with_legacy_attributes) {
      Error("unexpected-start-tag-in-foreign-content");
      PopOutOfForeignContent();
      force_html_next_ = true;
      return false;  // reprocess with the rules for the current insertion mode
    }

    Token adjusted = token;
    const Element* node = AdjustedCurrentNode();
    const Namespace ns = node->namespace_uri();
    if (ns == Namespace::kMathML) AdjustMathmlAttributes(&adjusted);
    if (ns == Namespace::kSvg) {
      AdjustSvgTagName(&adjusted);
      AdjustSvgAttributes(&adjusted);
    }
    AdjustForeignAttributes(&adjusted);
    Element* element = InsertForeignElement(adjusted, ns);
    if (adjusted.self_closing) {
      // Self-closing is acknowledged in foreign content: the element is popped.
      if (adjusted.name == "script" && element != nullptr && element->IsSvgElement()) {
        PopCurrent();
      } else {
        PopCurrent();
      }
    }
    return true;
  }

  bool HandleForeignEndTag(const Token& token) {
    if (token.name == "br" || token.name == "p") {
      // Like the breakout start tags: pop out of foreign content, then process
      // the end tag with the rules for the current insertion mode ("in body"
      // turns </br> and </p> into the matching start tag).
      Error("unexpected-end-tag-in-foreign-content");
      PopOutOfForeignContent();
      force_html_next_ = true;
      return false;
    }
    if (token.name == "script" && CurrentNode() != nullptr && CurrentNode()->IsSvgElement() &&
        CurrentNode()->tag_name() == "script") {
      PopCurrent();
      return true;
    }
    Element* node = CurrentNode();
    if (node == nullptr) return true;
    if (ToAsciiLowerString(node->tag_name()) != token.name) Error("unexpected-end-tag-in-foreign-content");
    for (;;) {
      if (node == open_.front()) return true;  // topmost element (fragment case)
      if (ToAsciiLowerString(node->tag_name()) == token.name) {
        while (open_.size() > 1) {
          Element* popped = open_.back();
          open_.pop_back();
          if (popped == node) break;
        }
        return true;
      }
      const int index = IndexInStack(node);
      if (index <= 0) return true;
      node = open_[static_cast<std::size_t>(index) - 1];
      if (!node->IsHtmlElement()) continue;
      force_html_next_ = true;
      return false;  // process with the rules for the current insertion mode
    }
  }

  // Pops until the current node is an HTML element or an integration point.
  void PopOutOfForeignContent() {
    while (CurrentNode() != nullptr && !CurrentNode()->IsHtmlElement() &&
           !IsMathmlTextIntegrationPoint(CurrentNode()) && !IsHtmlIntegrationPoint(CurrentNode())) {
      open_.pop_back();
    }
  }

  // ------------------------------------------------------------------ modes

  bool HandleInitial(const Token& token) {
    switch (token.type) {
      case TokenType::kDoctype:
        InsertDoctype(token);
        document_->set_quirks_mode(QuirksModeForDoctype(token));
        mode_ = Mode::kBeforeHtml;
        return true;
      case TokenType::kComment:
        InsertCommentAt(document_.get(), token);
        return true;
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return true;
        break;
      default:
        break;
    }
    // No DOCTYPE: the document is in quirks mode.
    document_->set_quirks_mode(QuirksMode::kQuirks);
    mode_ = Mode::kBeforeHtml;
    return false;  // reprocess
  }

  bool HandleBeforeHtml(const Token& token) {
    switch (token.type) {
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kComment:
        InsertCommentAt(document_.get(), token);
        return true;
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return true;
        break;
      case TokenType::kStartTag:
        if (token.name == "html") {
          auto html = CreateElement(token);
          Element* raw = html.get();
          document_->AppendChild(std::move(html));
          open_.push_back(raw);
          mode_ = Mode::kBeforeHead;
          return true;
        }
        break;
      case TokenType::kEndTag:
        if (IsOneOf(token.name, {"head", "body", "html", "br"})) break;  // "anything else" below
        Error("unexpected-end-tag");
        return true;
      default:
        break;
    }
    auto html = std::make_unique<Element>("html");
    Element* raw = html.get();
    document_->AppendChild(std::move(html));
    open_.push_back(raw);
    mode_ = Mode::kBeforeHead;
    return false;  // reprocess
  }

  bool HandleBeforeHead(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return true;
        break;
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        if (token.name == "head") {
          head_ = InsertHtmlElement(token);
          mode_ = Mode::kInHead;
          return true;
        }
        break;
      case TokenType::kEndTag:
        if (IsOneOf(token.name, {"head", "body", "html", "br"})) break;  // "anything else" below
        Error("unexpected-end-tag");
        return true;
      default:
        break;
    }
    head_ = InsertHtmlElement(StartTag("head"));
    mode_ = Mode::kInHead;
    return false;  // reprocess
  }

  bool HandleInHead(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) {
          InsertCharacter(token.data);
          return true;
        }
        break;
      case TokenType::kComment:
        InsertComment(token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kEndOfFile:
        if (IsHtmlElementNamed(CurrentNode(), "template")) return HandleInTemplate(token);
        break;  // "anything else": pop the head element and reprocess
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (name == "html") return HandleInBody(token);
        if (name == "head") {
          Error("unexpected-start-tag");
          return true;
        }
        if (IsOneOf(name, {"base", "basefont", "bgsound", "link", "meta"})) {
          InsertAndPop(token);
          return true;
        }
        if (name == "title") {
          InsertHtmlElement(token);
          SwitchToText(TokenizerState::kRCDATA, mode_);
          return true;
        }
        if (name == "noscript") {
          if (options_.scripting) {
            InsertHtmlElement(token);
            SwitchToText(TokenizerState::kRAWTEXT, mode_);
          } else {
            InsertHtmlElement(token);
            mode_ = Mode::kInHeadNoscript;
          }
          return true;
        }
        if (name == "style" || name == "noframes") {
          InsertHtmlElement(token);
          SwitchToText(TokenizerState::kRAWTEXT, mode_);
          return true;
        }
        if (name == "template") {
          InsertTemplateElement(token);
          return true;
        }
        if (name == "script") {
          InsertHtmlElement(token);
          SwitchToText(TokenizerState::kScriptData, mode_);
          return true;
        }
        break;  // any other start tag
      }
      case TokenType::kEndTag:
        if (token.name == "head") {
          PopCurrent();
          mode_ = Mode::kAfterHead;
          return true;
        }
        if (token.name == "template") return HandleTemplateEndTag();
        if (IsOneOf(token.name, {"body", "html", "br"})) break;  // "anything else" below
        Error("unexpected-end-tag");
        return true;
      default:
        break;
    }
    PopCurrent();  // pop the head element
    mode_ = Mode::kAfterHead;
    return false;  // reprocess
  }

  // "in head noscript" (scripting disabled).
  bool HandleInHeadNoscript(const Token& token) {
    switch (token.type) {
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (name == "html") return HandleInBody(token);
        if (IsOneOf(name, {"basefont", "bgsound", "link", "meta", "noframes", "style"})) {
          return HandleInHead(token);
        }
        if (name == "head" || name == "noscript") {
          Error("unexpected-start-tag");
          return true;
        }
        break;  // anything else
      }
      case TokenType::kEndTag:
        if (token.name == "noscript") {
          PopCurrent();  // the noscript element; the new current node is head
          mode_ = Mode::kInHead;
          return true;
        }
        if (token.name == "br") break;  // anything else
        Error("unexpected-end-tag");
        return true;
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return HandleInHead(token);
        break;
      case TokenType::kComment:
        return HandleInHead(token);
      default:
        break;
    }
    Error("unexpected-token-in-head-noscript");
    PopCurrent();  // the noscript element
    mode_ = Mode::kInHead;
    return false;  // reprocess
  }

  // A template start tag: marker, frameset-ok "not ok", "in template" mode and
  // the template element with its contents (WHATWG HTML Standard §13.2.6.4.4).
  void InsertTemplateElement(const Token& token) {
    PushMarker();
    frameset_ok_ = false;
    mode_ = Mode::kInTemplate;
    template_modes_.push_back(Mode::kInTemplate);
    // The insertion location is computed before the template is pushed.
    const InsertionLocation location = AdjustedLocation(AppropriatePlace(nullptr));
    std::unique_ptr<Element> element = CreateElement(token);
    Element* raw = element.get();
    raw->EnsureTemplateContent();
    InsertNodeAt(location, std::move(element));
    open_.push_back(raw);
  }

  // A template end tag ("in head" rules). Returns true when handled.
  bool HandleTemplateEndTag() {
    if (!HasTemplateOnStack()) {
      Error("unexpected-end-tag");
      return true;
    }
    GenerateAllImpliedEndTagsThoroughly();
    if (!IsHtmlElementNamed(CurrentNode(), "template")) Error("unexpected-end-tag");
    while (open_.size() > 1) {
      Element* popped = open_.back();
      open_.pop_back();
      if (IsHtmlElementNamed(popped, "template")) break;
    }
    ClearFormattingToLastMarker();
    if (!template_modes_.empty()) template_modes_.pop_back();
    ResetInsertionMode();
    return true;
  }

  bool HasTemplateOnStack() const {
    for (const Element* element : open_) {
      if (IsHtmlElementNamed(element, "template")) return true;
    }
    return false;
  }

  // "An HTML parser is parsing template contents if there is a template
  // element on the stack of open elements, or the parser's fragment context
  // element is a template element."
  bool IsParsingTemplateContents() const {
    return HasTemplateOnStack() || IsHtmlElementNamed(fragment_context_, "template");
  }

  // "in template" insertion mode (WHATWG HTML Standard §13.2.6.4.18).
  bool HandleInTemplate(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
      case TokenType::kComment:
      case TokenType::kDoctype:
        return HandleInBody(token);
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (IsOneOf(name, {"base", "basefont", "bgsound", "link", "meta", "noframes", "script",
                           "style", "template", "title"})) {
          return HandleInHead(token);
        }
        Mode next = Mode::kInBody;
        if (IsOneOf(name, {"caption", "colgroup", "tbody", "tfoot", "thead"})) {
          next = Mode::kInTable;
        } else if (name == "col") {
          next = Mode::kInColumnGroup;
        } else if (name == "tr") {
          next = Mode::kInTableBody;
        } else if (name == "td" || name == "th") {
          next = Mode::kInRow;
        }
        if (!template_modes_.empty()) template_modes_.pop_back();
        template_modes_.push_back(next);
        mode_ = next;
        return false;  // reprocess
      }
      case TokenType::kEndTag:
        if (token.name == "template") return HandleInHead(token);
        Error("unexpected-end-tag");
        return true;
      case TokenType::kEndOfFile:
        if (!HasTemplateOnStack()) return true;  // stop parsing (fragment case)
        Error("eof-in-template");
        while (open_.size() > 1) {
          Element* popped = open_.back();
          open_.pop_back();
          if (IsHtmlElementNamed(popped, "template")) break;
        }
        ClearFormattingToLastMarker();
        if (!template_modes_.empty()) template_modes_.pop_back();
        ResetInsertionMode();
        return false;  // reprocess
    }
    return true;
  }

  bool HandleAfterHead(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) {
          InsertCharacter(token.data);
          return true;
        }
        break;
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (name == "html") return HandleInBody(token);
        if (name == "body") {
          body_ = InsertHtmlElement(token);
          frameset_ok_ = false;
          mode_ = Mode::kInBody;
          return true;
        }
        if (name == "frameset") {
          InsertHtmlElement(token);
          mode_ = Mode::kInFrameset;
          return true;
        }
        if (IsOneOf(name, {"base", "basefont", "bgsound", "link", "meta", "noframes", "script",
                           "style", "template", "title"})) {
          Error("unexpected-start-tag");
          if (head_ != nullptr) {
            // The head element goes back on the stack for the "in head" rules
            // (so that the new element is inserted into it) and is removed from
            // the stack again afterwards, even when the rules switched to the
            // "text" mode and left the new element on top.
            open_.push_back(head_);
            const bool handled = HandleInHead(token);
            RemoveFromStack(head_);
            return handled;
          }
          break;
        }
        break;
      }
      case TokenType::kEndTag:
        if (token.name == "template") return HandleInHead(token);
        if (IsOneOf(token.name, {"body", "html", "br"})) break;  // "anything else" below
        Error("unexpected-end-tag");
        return true;
      default:
        break;
    }
    body_ = InsertHtmlElement(StartTag("body"));
    frameset_ok_ = true;
    mode_ = Mode::kInBody;
    return false;  // reprocess
  }

  bool HandleInBody(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsNullCharacterToken(token)) {
          Error("unexpected-null-character");
          return true;
        }
        if (IsWhitespaceCharacterToken(token)) {
          ReconstructActiveFormatting();
          InsertCharacter(token.data);
          return true;
        }
        ReconstructActiveFormatting();
        InsertCharacter(token.data);
        frameset_ok_ = false;
        return true;
      case TokenType::kComment:
        InsertComment(token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kEndOfFile:
        if (!template_modes_.empty()) return HandleInTemplate(token);
        return true;  // stop
      case TokenType::kStartTag:
        return HandleInBodyStartTag(token);
      case TokenType::kEndTag:
        return HandleInBodyEndTag(token);
    }
    return true;
  }

  bool HandleInBodyStartTag(const Token& token) {
    const std::string& name = token.name;
    if (name == "html") {
      Error("unexpected-start-tag");
      if (HasTemplateOnStack()) return true;
      if (!open_.empty()) MergeAttributes(open_.front(), token);
      return true;
    }
    if (IsOneOf(name, {"base", "basefont", "bgsound", "link", "meta", "noframes", "script", "style",
                       "template", "title"})) {
      return HandleInHead(token);
    }
    if (name == "body") {
      Error("unexpected-start-tag");
      if (open_.size() < 2 || !IsHtmlElementNamed(open_[1], "body") || HasTemplateOnStack()) {
        return true;
      }
      MergeAttributes(open_[1], token);
      frameset_ok_ = false;
      return true;
    }
    if (name == "frameset") {
      Error("unexpected-start-tag");
      if (open_.size() < 2 || !IsHtmlElementNamed(open_[1], "body") || !frameset_ok_) return true;
      // The body element leaves the tree, everything above html leaves the stack.
      if (open_[1]->parent() != nullptr) static_cast<void>(open_[1]->Detach());
      open_.resize(1);
      body_ = nullptr;
      InsertHtmlElement(token);
      mode_ = Mode::kInFrameset;
      return true;
    }
    if (IsOneOf(name, {"address", "article", "aside", "blockquote", "center", "details", "dialog",
                       "dir", "div", "dl", "fieldset", "figcaption", "figure", "footer", "header",
                       "hgroup", "main", "menu", "nav", "ol", "p", "search", "section", "summary",
                       "ul"})) {
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      InsertHtmlElement(token);
      return true;
    }
    if (IsHeading(name)) {
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      if (CurrentNode() != nullptr && CurrentNode()->IsHtmlElement() &&
          IsHeading(CurrentNode()->tag_name())) {
        Error("unexpected-start-tag");
        PopCurrent();
      }
      InsertHtmlElement(token);
      return true;
    }
    if (name == "pre" || name == "listing") {
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      InsertHtmlElement(token);
      ignore_next_newline_ = true;
      frameset_ok_ = false;
      return true;
    }
    if (name == "form") {
      const bool in_template = IsParsingTemplateContents();
      if (form_ != nullptr && !in_template) {
        Error("unexpected-start-tag");
        return true;
      }
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      Element* element = InsertHtmlElement(token);
      if (!in_template) form_ = element;
      return true;
    }
    if (name == "li" || name == "dd" || name == "dt") {
      frameset_ok_ = false;
      // "li" closes an open "li"; "dd" and "dt" close an open "dd" or "dt".
      const bool closes_dd_dt = name == "dd" || name == "dt";
      for (std::size_t i = open_.size(); i-- > 1;) {
        const Element* node = open_[i];
        if (node->IsHtmlElement()) {
          const std::string& node_name = node->tag_name();
          if (node_name == name || (closes_dd_dt && (node_name == "dd" || node_name == "dt"))) {
            GenerateImpliedEndTags(node_name);
            PopUntilPopped(node_name);
            break;
          }
          if (IsSpecialHtmlName(node_name) && !IsOneOf(node_name, {"address", "div", "p"})) break;
        } else if (IsSpecialElement(node)) {
          break;  // special foreign element (MathML mi/mo/mn/ms/mtext/annotation-xml, SVG ...)
        }
      }
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      InsertHtmlElement(token);
      return true;
    }
    if (name == "plaintext") {
      // The tokenizer switches to PLAINTEXT, but the tree builder stays in its
      // current insertion mode: the remaining character tokens are still
      // processed by that mode, which may reconstruct the active formatting
      // elements inside the plaintext element.
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      InsertHtmlElement(token);
      tokenizer_->SetState(TokenizerState::kPlaintext);
      return true;
    }
    if (name == "button") {
      if (HasInScope("button", Scope::kDefault)) {
        Error("unexpected-start-tag");
        GenerateImpliedEndTags("");
        PopUntilPopped("button");
      }
      ReconstructActiveFormatting();
      InsertHtmlElement(token);
      frameset_ok_ = false;
      return true;
    }
    if (name == "a") {
      int index = -1;
      for (int i = static_cast<int>(afe_.size()) - 1; i >= 0; --i) {
        if (afe_[i].element == nullptr) break;
        if (afe_[i].element->tag_name() == "a") {
          index = i;
          break;
        }
      }
      if (index >= 0) {
        Error("unexpected-start-tag");
        Element* previous = afe_[index].element;
        RunAdoptionAgency(EndTag("a"));
        const int afe = IndexInFormatting(previous);
        if (afe >= 0) afe_.erase(afe_.begin() + afe);
        const int stack = IndexInStack(previous);
        if (stack >= 0) open_.erase(open_.begin() + stack);
      }
      ReconstructActiveFormatting();
      if (Element* element = InsertHtmlElement(token)) PushFormatting(element, token);
      return true;
    }
    if (IsFormattingElement(name) && name != "nobr") {
      ReconstructActiveFormatting();
      if (Element* element = InsertHtmlElement(token)) PushFormatting(element, token);
      return true;
    }
    if (name == "nobr") {
      ReconstructActiveFormatting();
      if (HasInScope("nobr", Scope::kDefault)) {
        Error("unexpected-start-tag");
        RunAdoptionAgency(EndTag("nobr"));
        ReconstructActiveFormatting();
      }
      if (Element* element = InsertHtmlElement(token)) PushFormatting(element, token);
      return true;
    }
    if (IsOneOf(name, {"applet", "marquee", "object"})) {
      ReconstructActiveFormatting();
      InsertHtmlElement(token);
      PushMarker();
      frameset_ok_ = false;
      return true;
    }
    if (name == "table") {
      // In quirks mode a table does not close an open p element.
      if (document_->quirks_mode() != QuirksMode::kQuirks && HasInScope("p", Scope::kButton)) {
        ClosePElement();
      }
      InsertHtmlElement(token);
      frameset_ok_ = false;
      mode_ = Mode::kInTable;
      return true;
    }
    if (IsOneOf(name, {"area", "br", "embed", "img", "keygen", "wbr"})) {
      ReconstructActiveFormatting();
      InsertAndPop(token);
      frameset_ok_ = false;
      return true;
    }
    if (name == "input") {
      if (IsHtmlElementNamed(fragment_context_, "select")) {
        Error("unexpected-start-tag");
        return true;
      }
      if (HasInScope("select", Scope::kDefault)) {
        Error("unexpected-start-tag");
        PopUntilPopped("select");
      }
      ReconstructActiveFormatting();
      InsertAndPop(token);
      const std::string* type = FindAttribute(token, "type");
      if (type == nullptr || !EqualsIgnoreCase(*type, "hidden")) frameset_ok_ = false;
      return true;
    }
    if (IsOneOf(name, {"param", "source", "track"})) {
      InsertAndPop(token);
      return true;
    }
    if (name == "hr") {
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      if (HasInScope("select", Scope::kDefault)) {
        GenerateImpliedEndTags("");
        if (HasInScope("option", Scope::kDefault) || HasInScope("optgroup", Scope::kDefault)) {
          Error("unexpected-start-tag");
        }
      }
      InsertAndPop(token);
      frameset_ok_ = false;
      return true;
    }
    if (name == "image") {
      Error("unexpected-start-tag");
      Token corrected = token;
      corrected.name = "img";
      return HandleInBodyStartTag(corrected);
    }
    if (name == "textarea") {
      InsertHtmlElement(token);
      ignore_next_newline_ = true;
      SwitchToText(TokenizerState::kRCDATA, mode_);
      frameset_ok_ = false;
      return true;
    }
    if (name == "xmp") {
      if (HasInScope("p", Scope::kButton)) ClosePElement();
      ReconstructActiveFormatting();
      frameset_ok_ = false;
      InsertHtmlElement(token);
      SwitchToText(TokenizerState::kRAWTEXT, mode_);
      return true;
    }
    if (name == "iframe" || name == "noembed" || (name == "noscript" && options_.scripting)) {
      if (name == "iframe") frameset_ok_ = false;  // not for noembed / noscript
      InsertHtmlElement(token);
      SwitchToText(TokenizerState::kRAWTEXT, mode_);
      return true;
    }
    if (name == "select") {
      if (IsHtmlElementNamed(fragment_context_, "select")) {
        Error("unexpected-start-tag");
        return true;
      }
      if (HasInScope("select", Scope::kDefault)) {
        // A nested select closes the open one (like a </select> end tag).
        Error("unexpected-start-tag");
        PopUntilPopped("select");
        return true;
      }
      ReconstructActiveFormatting();
      InsertHtmlElement(token);
      frameset_ok_ = false;
      return true;
    }
    if (name == "option" || name == "optgroup") {
      if (HasInScope("select", Scope::kDefault)) {
        GenerateImpliedEndTags(name == "option" ? "optgroup" : "");
      } else if (IsHtmlElementNamed(CurrentNode(), "option")) {
        PopCurrent();
      }
      ReconstructActiveFormatting();
      InsertHtmlElement(token);
      return true;
    }
    if (name == "math" || name == "svg") {
      ReconstructActiveFormatting();
      Token adjusted = token;
      if (name == "math") {
        AdjustMathmlAttributes(&adjusted);
      } else {
        AdjustSvgAttributes(&adjusted);
      }
      AdjustForeignAttributes(&adjusted);
      InsertForeignElement(adjusted, name == "math" ? Namespace::kMathML : Namespace::kSvg);
      if (adjusted.self_closing) PopCurrent();
      return true;
    }
    if (IsOneOf(name, {"caption", "col", "colgroup", "frame", "head", "tbody", "td", "tfoot", "th",
                       "thead", "tr"})) {
      Error("unexpected-start-tag");
      return true;
    }
    // Any other start tag.
    ReconstructActiveFormatting();
    InsertHtmlElement(token);
    return true;
  }

  bool HandleInBodyEndTag(const Token& token) {
    const std::string& name = token.name;
    if (name == "template") return HandleInHead(token);
    if (name == "body") {
      if (!HasInScope("body", Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      if (HasUnexpectedNodeBeforeBodyEnd()) Error("unexpected-node-before-body-end");
      mode_ = Mode::kAfterBody;
      return true;
    }
    if (name == "html") {
      if (!HasInScope("body", Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      if (HasUnexpectedNodeBeforeBodyEnd()) Error("unexpected-node-before-body-end");
      mode_ = Mode::kAfterBody;
      return false;  // reprocess
    }
    if (IsOneOf(name, {"address", "article", "aside", "blockquote", "button", "center", "details",
                       "dialog", "dir", "div", "dl", "fieldset", "figcaption", "figure", "footer",
                       "header", "hgroup", "listing", "main", "menu", "nav", "ol", "pre", "search",
                       "section", "select", "summary", "ul"})) {
      if (!HasInScope(name, Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags("");
      PopUntilPopped(name);
      return true;
    }
    if (name == "form") {
      if (!IsParsingTemplateContents()) {
        Element* node = form_;
        form_ = nullptr;
        if (node == nullptr || !HasNodeInScope(node, Scope::kDefault)) {
          Error("unexpected-end-tag");
          return true;
        }
        GenerateImpliedEndTags("");
        if (CurrentNode() != node) Error("unexpected-end-tag");
        RemoveFromStack(node);
        return true;
      }
      if (!HasInScope("form", Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags("");
      if (!IsHtmlElementNamed(CurrentNode(), "form")) Error("unexpected-end-tag");
      PopUntilPopped("form");
      return true;
    }
    if (name == "p") {
      if (!HasInScope("p", Scope::kButton)) {
        Error("unexpected-end-tag");
        InsertHtmlElement(StartTag("p"));
      }
      GenerateImpliedEndTags("p");
      PopUntilPopped("p");
      return true;
    }
    if (name == "li") {
      if (!HasInScope("li", Scope::kListItem)) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags("li");
      PopUntilPopped("li");
      return true;
    }
    if (name == "dd" || name == "dt") {
      if (!HasInScope(name, Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags(name);
      PopUntilPopped(name);
      return true;
    }
    if (IsHeading(name)) {
      if (!HasHeadingInScope()) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags("");
      while (open_.size() > 1) {
        const bool heading =
            open_.back()->IsHtmlElement() && IsHeading(open_.back()->tag_name());
        open_.pop_back();
        if (heading) break;
      }
      return true;
    }
    if (IsFormattingElement(name)) {
      RunAdoptionAgency(token);
      return true;
    }
    if (IsOneOf(name, {"applet", "marquee", "object"})) {
      if (!HasInScope(name, Scope::kDefault)) {
        Error("unexpected-end-tag");
        return true;
      }
      GenerateImpliedEndTags("");
      PopUntilPopped(name);
      ClearFormattingToLastMarker();
      return true;
    }
    if (name == "br") {
      Error("unexpected-end-tag");
      ReconstructActiveFormatting();
      InsertAndPop(StartTag("br"));
      frameset_ok_ = false;
      return true;
    }
    AnyOtherEndTag(token);
    return true;
  }

  bool HandleText(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        InsertCharacter(token.data);
        return true;
      case TokenType::kEndOfFile:
        Error("eof-in-text");
        PopCurrent();
        mode_ = original_mode_;
        return false;  // reprocess
      case TokenType::kEndTag:
        // Any end tag closes the raw text element and returns to the original mode.
        PopCurrent();
        mode_ = original_mode_;
        return true;
      default:
        Error("unexpected-token-in-text");
        return true;
    }
  }

  // "in table" and the table sub-modes (WHATWG HTML Standard §13.2.6.4.9-§13.2.6.4.15).
  bool HandleInTable(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsTableTextContext(CurrentNode())) {
          pending_table_text_.clear();
          original_mode_ = mode_;
          mode_ = Mode::kInTableText;
          return false;  // reprocess
        }
        break;  // foster parenting below
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kEndOfFile:
        return HandleInBody(token);
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (name == "html") return HandleInBody(token);
        if (name == "caption") {
          ClearStackBackToTableContext();
          InsertHtmlElement(token);
          PushMarker();
          mode_ = Mode::kInCaption;
          return true;
        }
        if (name == "colgroup") {
          ClearStackBackToTableContext();
          InsertHtmlElement(token);
          mode_ = Mode::kInColumnGroup;
          return true;
        }
        if (name == "col") {
          ClearStackBackToTableContext();
          InsertHtmlElement(StartTag("colgroup"));
          mode_ = Mode::kInColumnGroup;
          return false;  // reprocess
        }
        if (IsOneOf(name, {"tbody", "tfoot", "thead"})) {
          ClearStackBackToTableContext();
          InsertHtmlElement(token);
          mode_ = Mode::kInTableBody;
          return true;
        }
        if (IsOneOf(name, {"td", "th", "tr"})) {
          ClearStackBackToTableContext();
          InsertHtmlElement(StartTag("tbody"));
          mode_ = Mode::kInTableBody;
          return false;  // reprocess
        }
        if (name == "table") {
          if (HasInScope("table", Scope::kTable)) {
            PopUntilPopped("table");
            ResetInsertionMode();
            return false;  // reprocess
          }
          Error("unexpected-start-tag");
          return true;
        }
        if (IsOneOf(name, {"style", "script", "template"})) return HandleInHead(token);
        if (name == "input") {
          const std::string* type = FindAttribute(token, "type");
          if (type != nullptr && EqualsIgnoreCase(*type, "hidden")) {
            Error("unexpected-start-tag");
            InsertAndPop(token);
            return true;
          }
          break;  // foster parenting below
        }
        if (name == "form") {
          Error("unexpected-start-tag");
          // "If the form element pointer is not null, and the parser is not
          // parsing template contents, then ignore the token."
          const bool parsing_template = IsParsingTemplateContents();
          if (form_ != nullptr && !parsing_template) return true;
          if (Element* element = InsertHtmlElement(token)) {
            if (!parsing_template) form_ = element;
            open_.pop_back();
          }
          return true;
        }
        break;  // foster parenting below
      }
      case TokenType::kEndTag: {
        const std::string& name = token.name;
        if (name == "table") {
          if (!HasInScope("table", Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          PopUntilPopped("table");
          ResetInsertionMode();
          return true;
        }
        if (name == "template") return HandleInHead(token);
        if (IsOneOf(name, {"body", "caption", "col", "colgroup", "html", "tbody", "td", "tfoot", "th",
                           "thead", "tr"})) {
          Error("unexpected-end-tag");
          return true;
        }
        break;  // foster parenting below
      }
    }
    // Anything else: foster parenting, then the "in body" rules.
    Error("unexpected-token-in-table");
    foster_parenting_ = true;
    const bool handled = HandleInBody(token);
    foster_parenting_ = false;
    return handled;
  }

  // Buffers character tokens so that a run of whitespace stays inside the
  // table while a run containing anything else is foster parented as a whole.
  bool HandleInTableText(const Token& token) {
    if (token.type == TokenType::kCharacter) {
      if (IsNullCharacterToken(token)) {
        Error("unexpected-null-character");
        return true;
      }
      pending_table_text_.append(token.data);
      return true;
    }
    // A non-character token ends the buffering. If any buffered character was
    // not whitespace, the whole run is processed with the "anything else"
    // branch of "in table": foster parenting and the "in body" rules.
    bool has_non_whitespace = false;
    for (char c : pending_table_text_) {
      if (!IsAsciiWhitespaceByte(c)) {
        has_non_whitespace = true;
        break;
      }
    }
    if (!pending_table_text_.empty()) {
      Token text = CharacterToken(pending_table_text_);
      pending_table_text_.clear();
      if (has_non_whitespace) {
        Error("unexpected-character-in-table");
        foster_parenting_ = true;
        HandleInBody(text);
        foster_parenting_ = false;
      } else {
        InsertCharacter(text.data);
      }
    }
    mode_ = original_mode_;
    return false;  // reprocess the token that ended the run
  }

  bool HandleInCaption(const Token& token) {
    switch (token.type) {
      case TokenType::kStartTag:
        if (IsOneOf(token.name, {"caption", "col", "colgroup", "tbody", "td", "tfoot", "th", "thead",
                                 "tr"})) {
          if (!HasInScope("caption", Scope::kTable)) {
            Error("unexpected-start-tag");
            return true;
          }
          CloseCaption();
          return false;  // reprocess
        }
        break;
      case TokenType::kEndTag:
        if (token.name == "caption") {
          if (!HasInScope("caption", Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          CloseCaption();
          return true;
        }
        if (token.name == "table") {
          if (!HasInScope("caption", Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          CloseCaption();
          return false;  // reprocess
        }
        if (IsOneOf(token.name, {"body", "col", "colgroup", "html", "tbody", "td", "tfoot", "th",
                                 "thead", "tr"})) {
          Error("unexpected-end-tag");
          return true;
        }
        break;
      default:
        break;
    }
    return HandleInBody(token);
  }

  bool HandleInColumnGroup(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) {
          InsertCharacter(token.data);
          return true;
        }
        break;
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kEndOfFile:
        return HandleInBody(token);
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        if (token.name == "col") {
          InsertAndPop(token);
          return true;
        }
        if (token.name == "template") return HandleInHead(token);
        break;
      case TokenType::kEndTag:
        if (token.name == "colgroup") {
          if (CurrentNode() == nullptr || CurrentNode()->tag_name() != "colgroup") {
            Error("unexpected-end-tag");
            return true;
          }
          PopCurrent();
          mode_ = Mode::kInTable;
          return true;
        }
        if (token.name == "col") {
          Error("unexpected-end-tag");
          return true;
        }
        if (token.name == "template") return HandleInHead(token);
        if (token.name == "html") return HandleInBody(token);
        break;
    }
    // Anything else: leave the column group (if we are in one) and retry in "in table".
    if (CurrentNode() == nullptr || CurrentNode()->tag_name() != "colgroup") {
      Error("unexpected-token-in-column-group");
      return true;
    }
    PopCurrent();
    mode_ = Mode::kInTable;
    return false;  // reprocess
  }

  bool HandleInTableBody(const Token& token) {
    switch (token.type) {
      case TokenType::kStartTag:
        if (token.name == "tr") {
          ClearStackBackToTableBodyContext();
          InsertHtmlElement(token);
          mode_ = Mode::kInRow;
          return true;
        }
        if (token.name == "td" || token.name == "th") {
          ClearStackBackToTableBodyContext();
          InsertHtmlElement(StartTag("tr"));
          mode_ = Mode::kInRow;
          return false;  // reprocess
        }
        if (IsOneOf(token.name, {"caption", "col", "colgroup", "tbody", "tfoot", "thead"})) {
          if (!HasTableSectionInTableScope()) {
            Error("unexpected-start-tag");
            return true;
          }
          CloseTableSection();
          return false;  // reprocess
        }
        break;
      case TokenType::kEndTag:
        if (IsOneOf(token.name, {"tbody", "tfoot", "thead"})) {
          if (!HasInScope(token.name, Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          ClearStackBackToTableBodyContext();
          PopUntilPopped(token.name);
          mode_ = Mode::kInTable;
          return true;
        }
        if (token.name == "table") {
          if (!HasTableSectionInTableScope()) {
            Error("unexpected-end-tag");
            return true;
          }
          CloseTableSection();
          return false;  // reprocess
        }
        if (IsOneOf(token.name, {"body", "caption", "col", "colgroup", "html", "td", "th", "tr"})) {
          Error("unexpected-end-tag");
          return true;
        }
        break;
      default:
        break;
    }
    return HandleInTable(token);
  }

  bool HandleInRow(const Token& token) {
    switch (token.type) {
      case TokenType::kStartTag:
        if (token.name == "td" || token.name == "th") {
          ClearStackBackToTableRowContext();
          InsertHtmlElement(token);
          PushMarker();
          mode_ = Mode::kInCell;
          return true;
        }
        if (IsOneOf(token.name, {"caption", "col", "colgroup", "tbody", "tfoot", "thead", "tr"})) {
          if (!HasInScope("tr", Scope::kTable)) {
            Error("unexpected-start-tag");
            return true;
          }
          CloseRow();
          return false;  // reprocess
        }
        break;
      case TokenType::kEndTag:
        if (token.name == "tr") {
          if (!HasInScope("tr", Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          CloseRow();
          return true;
        }
        if (token.name == "table" || IsOneOf(token.name, {"tbody", "tfoot", "thead"})) {
          if (IsOneOf(token.name, {"tbody", "tfoot", "thead"}) &&
              !HasInScope(token.name, Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          if (!HasInScope("tr", Scope::kTable)) {
            if (token.name != "table") return true;
            Error("unexpected-end-tag");
            return true;
          }
          CloseRow();
          return false;  // reprocess
        }
        if (IsOneOf(token.name, {"body", "caption", "col", "colgroup", "html", "td", "th"})) {
          Error("unexpected-end-tag");
          return true;
        }
        break;
      default:
        break;
    }
    return HandleInTable(token);
  }

  bool HandleInCell(const Token& token) {
    switch (token.type) {
      case TokenType::kStartTag:
        if (IsOneOf(token.name, {"caption", "col", "colgroup", "tbody", "td", "tfoot", "th", "thead",
                                 "tr"})) {
          if (!HasCellInTableScope()) {
            Error("unexpected-start-tag");
            return true;
          }
          CloseCell();
          return false;  // reprocess
        }
        break;
      case TokenType::kEndTag:
        if (token.name == "td" || token.name == "th") {
          if (!HasInScope(token.name, Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          GenerateImpliedEndTags("");
          PopUntilPopped(token.name);
          ClearFormattingToLastMarker();
          mode_ = Mode::kInRow;
          return true;
        }
        if (IsOneOf(token.name, {"body", "caption", "col", "colgroup", "html"})) {
          Error("unexpected-end-tag");
          return true;
        }
        if (IsOneOf(token.name, {"table", "tbody", "tfoot", "thead", "tr"})) {
          if (!HasInScope(token.name, Scope::kTable)) {
            Error("unexpected-end-tag");
            return true;
          }
          CloseCell();
          return false;  // reprocess
        }
        break;
      default:
        break;
    }
    return HandleInBody(token);
  }

  bool HandleAfterBody(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return HandleInBody(token);
        break;
      case TokenType::kComment:
        InsertCommentAt(open_.empty() ? static_cast<Node*>(document_.get()) : open_.front(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        break;
      case TokenType::kEndTag:
        if (token.name == "html") {
          if (fragment_context_ != nullptr) {
            Error("unexpected-end-tag");  // fragment case: ignore the token
            return true;
          }
          mode_ = Mode::kAfterAfterBody;
          return true;
        }
        break;
      case TokenType::kEndOfFile:
        return true;
    }
    Error("unexpected-token-after-body");
    mode_ = Mode::kInBody;
    return false;  // reprocess
  }

  bool HandleInFrameset(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) {
          InsertCharacter(token.data);
          return true;
        }
        break;
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag: {
        const std::string& name = token.name;
        if (name == "html") return HandleInBody(token);
        if (name == "frameset") {
          InsertHtmlElement(token);
          return true;
        }
        if (name == "frame") {
          InsertAndPop(token);
          return true;
        }
        if (name == "noframes") return HandleInHead(token);
        break;
      }
      case TokenType::kEndTag:
        if (token.name == "frameset") {
          if (IsHtmlElementNamed(CurrentNode(), "html")) {
            Error("unexpected-end-tag");
            return true;
          }
          PopCurrent();
          // "If the parser's fragment context element is null and the current
          // node is no longer a frameset element, then switch to after frameset."
          if (fragment_context_ == nullptr && !IsHtmlElementNamed(CurrentNode(), "frameset")) {
            mode_ = Mode::kAfterFrameset;
          }
          return true;
        }
        break;
      case TokenType::kEndOfFile:
        Error("eof-in-frameset");
        return true;
    }
    Error("unexpected-token-in-frameset");
    return true;
  }

  bool HandleAfterFrameset(const Token& token) {
    switch (token.type) {
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) {
          InsertCharacter(token.data);
          return true;
        }
        break;
      case TokenType::kComment:
        InsertCommentAt(CurrentNode(), token);
        return true;
      case TokenType::kDoctype:
        Error("unexpected-doctype");
        return true;
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        if (token.name == "noframes") return HandleInHead(token);
        break;
      case TokenType::kEndTag:
        if (token.name == "html") {
          mode_ = Mode::kAfterAfterFrameset;
          return true;
        }
        break;
      case TokenType::kEndOfFile:
        return true;
    }
    Error("unexpected-token-after-frameset");
    return true;
  }

  bool HandleAfterAfterFrameset(const Token& token) {
    switch (token.type) {
      case TokenType::kComment:
        InsertCommentAt(document_.get(), token);
        return true;
      case TokenType::kDoctype:
        return HandleInBody(token);
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return HandleInBody(token);
        break;
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        if (token.name == "noframes") return HandleInHead(token);
        break;
      case TokenType::kEndOfFile:
        return true;
      default:
        break;
    }
    Error("unexpected-token-after-after-frameset");
    return true;  // ignore
  }

  bool HandleAfterAfterBody(const Token& token) {
    switch (token.type) {
      case TokenType::kComment:
        InsertCommentAt(document_.get(), token);
        return true;
      case TokenType::kDoctype:
        return HandleInBody(token);
      case TokenType::kCharacter:
        if (IsWhitespaceCharacterToken(token)) return HandleInBody(token);
        break;
      case TokenType::kStartTag:
        if (token.name == "html") return HandleInBody(token);
        break;
      case TokenType::kEndOfFile:
        return true;
      default:
        break;
    }
    Error("unexpected-token-after-after-body");
    mode_ = Mode::kInBody;
    return false;  // reprocess
  }

  // ------------------------------------------------------------- tree helpers

  Element* CurrentNode() const { return open_.empty() ? nullptr : open_.back(); }

  void Error(const char* code) {
    errors_.push_back(ParseError{tokenizer_ != nullptr ? tokenizer_->position() : 0, code});
  }

  static std::unique_ptr<Element> CreateElement(const Token& token, Namespace ns = Namespace::kHtml) {
    auto element = std::make_unique<Element>(token.name, ns);
    for (const Attribute& attribute : token.attributes) {
      if (attribute.ns == AttributeNamespace::kNone) {
        element->SetAttribute(attribute.name, attribute.value);
      } else {
        element->SetAttributeNs(attribute.ns, attribute.prefix, attribute.name, attribute.value);
      }
    }
    return element;
  }

  static const std::string* FindAttribute(const Token& token, std::string_view name) {
    for (const Attribute& attribute : token.attributes) {
      if (attribute.name == name) return &attribute.value;
    }
    return nullptr;
  }

  static void MergeAttributes(Element* element, const Token& token) {
    for (const Attribute& attribute : token.attributes) {
      if (!element->HasAttribute(attribute.QualifiedName())) {
        element->SetAttribute(attribute.name, attribute.value);
      }
    }
  }

  // "Find the appropriate place for inserting a node" (WHATWG HTML Standard
  // §13.2.6.1). A template element redirects to its template contents; foster
  // parenting uses the last template or table on the stack.
  InsertionLocation AppropriatePlace(Node* override_target) const {
    Node* target = override_target != nullptr ? override_target : CurrentNode();
    Node* reference = nullptr;
    if (foster_parenting_ && target != nullptr && target->type() == NodeType::kElement &&
        IsTableContext(static_cast<const Element*>(target))) {
      const Element* last = nullptr;
      for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
        if (IsHtmlElementNamed(*it, "template") || IsHtmlElementNamed(*it, "table")) {
          last = *it;
          break;
        }
      }
      if (last == nullptr) return InsertionLocation{open_.front(), nullptr};  // fragment case
      if (IsHtmlElementNamed(last, "template")) {
        target = const_cast<Element*>(last);
      } else if (last->parent() != nullptr) {
        target = last->parent();
        reference = const_cast<Element*>(last);
      } else {
        const int index = IndexInStack(last);
        target = index > 0 ? open_[static_cast<std::size_t>(index) - 1] : open_.front();
      }
    }
    if (target != nullptr && target->type() == NodeType::kElement &&
        IsHtmlElementNamed(static_cast<const Element*>(target), "template")) {
      Element* template_element = static_cast<Element*>(target);
      return InsertionLocation{template_element->EnsureTemplateContent(), nullptr};
    }
    return InsertionLocation{target, reference};
  }

  // "Adjusted insertion location": in the fragment case every insertion into
  // the parser's root html element is redirected to the fragment.
  InsertionLocation AdjustedLocation(const InsertionLocation& location) const {
    if (fragment_ != nullptr && root_element_ != nullptr && location.parent == root_element_) {
      return InsertionLocation{fragment_.get(), nullptr};
    }
    return location;
  }

  static Node* InsertNodeAt(const InsertionLocation& location, std::unique_ptr<Node> node) {
    return location.before != nullptr ? location.parent->InsertBefore(std::move(node), location.before)
                                      : location.parent->AppendChild(std::move(node));
  }

  // "Insert a foreign element": create the element in `ns`, insert it at the
  // adjusted insertion location and push it onto the stack of open elements.
  Element* InsertForeignElement(const Token& token, Namespace ns) {
    if (open_.size() >= options_.max_depth) {
      Error("maximum-element-depth-exceeded");
      return nullptr;
    }
    std::unique_ptr<Element> element = CreateElement(token, ns);
    Element* raw = element.get();
    InsertNodeAt(AdjustedLocation(AppropriatePlace(nullptr)), std::move(element));
    open_.push_back(raw);
    return raw;
  }

  Element* InsertHtmlElement(const Token& token) { return InsertForeignElement(token, Namespace::kHtml); }

  void InsertAndPop(const Token& token) {
    if (InsertHtmlElement(token) != nullptr) open_.pop_back();
  }

  void InsertCharacter(const std::string& utf8) {
    const InsertionLocation location = AdjustedLocation(AppropriatePlace(nullptr));
    if (location.parent == nullptr || location.parent->type() == NodeType::kDocument) return;
    if (location.before != nullptr) {
      if (location.before->parent() != location.parent) return;
      Node* previous = location.before->previous_sibling();
      if (previous != nullptr && previous->type() == NodeType::kText) {
        static_cast<Text*>(previous)->AppendData(utf8);
        return;
      }
      location.parent->InsertBefore(std::make_unique<Text>(utf8), location.before);
      return;
    }
    Node* last = location.parent->last_child();
    if (last != nullptr && last->type() == NodeType::kText) {
      static_cast<Text*>(last)->AppendData(utf8);
      return;
    }
    location.parent->AppendChild(std::make_unique<Text>(utf8));
  }

  // "Insert a comment" at the adjusted insertion location.
  void InsertComment(const Token& token) {
    InsertCommentAt(AdjustedLocation(AppropriatePlace(nullptr)), token);
  }

  // "Insert a comment given (parent, null)": the adjusted insertion location
  // redirects a template element to its template contents.
  void InsertCommentAt(Node* parent, const Token& token) {
    InsertCommentAt(AdjustedLocation(AppropriatePlace(parent)), token);
  }

  void InsertCommentAt(const InsertionLocation& location, const Token& token) {
    if (location.parent == nullptr) return;
    if (location.before != nullptr && location.before->parent() != location.parent) return;
    std::unique_ptr<Comment> comment = std::make_unique<Comment>(token.data);
    if (location.before != nullptr) {
      location.parent->InsertBefore(std::move(comment), location.before);
    } else {
      location.parent->AppendChild(std::move(comment));
    }
  }

  void InsertDoctype(const Token& token) {
    document_->AppendChild(std::make_unique<DocumentType>(token.name, token.public_id, token.system_id));
  }

  void SwitchToText(TokenizerState state, Mode original) {
    tokenizer_->SetState(state);
    original_mode_ = original;
    mode_ = Mode::kText;
  }

  void PopCurrent() {
    if (open_.size() > 1) open_.pop_back();
  }

  // Pops until an HTML element with this name has been popped.
  void PopUntilPopped(std::string_view name) {
    while (open_.size() > 1) {
      const bool match = IsHtmlElementNamed(open_.back(), name);
      open_.pop_back();
      if (match) return;
    }
  }

  void ClearStackBackTo(std::initializer_list<std::string_view> context) {
    while (open_.size() > 1 && !IsHtmlElementOneOf(open_.back(), context)) open_.pop_back();
  }

  // "Table context", "table body context" and "table row context" (WHATWG HTML
  // Standard §13.2.6.4.9-§13.2.6.4.15). The body and row variants also stop at
  // "table": the sub-modes always run inside a table, so stopping there only
  // matters when the element depth limit blocked the implied tbody / tr, and it
  // keeps the table itself from being popped by mistake.
  void ClearStackBackToTableContext() { ClearStackBackTo({"table", "template", "html"}); }
  void ClearStackBackToTableBodyContext() {
    ClearStackBackTo({"tbody", "tfoot", "thead", "table", "template", "html"});
  }
  void ClearStackBackToTableRowContext() { ClearStackBackTo({"tr", "table", "template", "html"}); }

  static bool IsTableTextContext(const Element* node) {
    return IsHtmlElementOneOf(node, {"table", "tbody", "template", "tfoot", "thead", "tr"});
  }

  bool HasTableSectionInTableScope() const {
    return HasInScopeMatching(
        [](const Element* node) {
          return IsHtmlElementOneOf(node, {"tbody", "tfoot", "thead"});
        },
        Scope::kTable);
  }

  bool HasCellInTableScope() const {
    return HasInScopeMatching(
        [](const Element* node) { return IsHtmlElementOneOf(node, {"td", "th"}); }, Scope::kTable);
  }

  // Index of the nearest HTML td / th in table scope, or open_.size() when there is none.
  std::size_t CellIndexInTableScope() const {
    for (std::size_t i = open_.size(); i-- > 0;) {
      const Element* node = open_[i];
      if (IsHtmlElementOneOf(node, {"td", "th"})) return i;
      if (IsHtmlElementOneOf(node, {"table", "html", "template"})) break;
    }
    return open_.size();
  }

  void CloseCaption() {
    GenerateImpliedEndTags("");
    PopUntilPopped("caption");
    ClearFormattingToLastMarker();
    mode_ = Mode::kInTable;
  }

  void CloseTableSection() {
    ClearStackBackToTableBodyContext();
    if (open_.size() > 1 && IsHtmlElementOneOf(open_.back(), {"tbody", "tfoot", "thead"})) {
      open_.pop_back();
    }
    mode_ = Mode::kInTable;
  }

  void CloseRow() {
    ClearStackBackToTableRowContext();
    if (open_.size() > 1 && IsHtmlElementNamed(open_.back(), "tr")) open_.pop_back();
    mode_ = Mode::kInTableBody;
  }

  // "Close the cell": implied end tags, pop through the nearest td / th, clear
  // the active formatting elements up to the last marker, switch to "in row".
  void CloseCell() {
    const std::size_t cell = CellIndexInTableScope();
    if (cell == open_.size()) return;
    GenerateImpliedEndTags("");
    while (open_.size() > cell) open_.pop_back();
    ClearFormattingToLastMarker();
    mode_ = Mode::kInRow;
  }

  // "Generate implied end tags": only HTML elements are considered.
  void GenerateImpliedEndTags(std::string_view except) {
    while (open_.size() > 1) {
      const Element* node = open_.back();
      if (!node->IsHtmlElement() || node->tag_name() == except) break;
      if (!IsOneOf(node->tag_name(),
                   {"dd", "dt", "li", "optgroup", "option", "p", "rb", "rp", "rt", "rtc"})) {
        break;
      }
      open_.pop_back();
    }
  }

  // "Generate all implied end tags thoroughly".
  void GenerateAllImpliedEndTagsThoroughly() {
    while (open_.size() > 1) {
      const Element* node = open_.back();
      if (!node->IsHtmlElement()) break;
      if (!IsOneOf(node->tag_name(), {"caption", "colgroup", "dd", "dt", "li", "optgroup", "option",
                                      "p", "rb", "rp", "rt", "rtc", "tbody", "td", "tfoot", "th",
                                      "thead", "tr"})) {
        break;
      }
      open_.pop_back();
    }
  }

  void ClosePElement() {
    GenerateImpliedEndTags("p");
    PopUntilPopped("p");
  }

  // "Has an element in the specific scope": walks the stack from the current
  // node and stops at the first element that bounds the scope.
  static bool IsScopeBoundaryFor(const Element* node, Scope scope) {
    switch (scope) {
      case Scope::kDefault:
        return IsDefaultScopeBoundary(node);
      case Scope::kButton:
        return IsDefaultScopeBoundary(node) || IsHtmlElementNamed(node, "button");
      case Scope::kListItem:
        return IsDefaultScopeBoundary(node) || IsHtmlElementOneOf(node, {"ol", "ul"});
      case Scope::kTable:
        return IsHtmlElementOneOf(node, {"html", "table", "template"});
    }
    return false;
  }

  template <typename Match>
  bool HasInScopeMatching(Match&& match, Scope scope) const {
    for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
      const Element* node = *it;
      if (match(node)) return true;
      if (IsScopeBoundaryFor(node, scope)) return false;
    }
    return false;
  }

  // "Has an element in scope": matches HTML elements with this tag name.
  bool HasInScope(std::string_view target, Scope scope) const {
    return HasInScopeMatching([target](const Element* node) { return IsHtmlElementNamed(node, target); },
                              scope);
  }

  // "Has node in scope": the node itself is looked up, not its tag name.
  bool HasNodeInScope(const Element* node, Scope scope) const {
    if (node == nullptr) return false;
    for (auto it = open_.rbegin(); it != open_.rend(); ++it) {
      if (*it == node) return true;
      if (IsScopeBoundaryFor(*it, scope)) return false;
    }
    return false;
  }

  // "Remove an element from the stack of open elements": the element leaves the
  // stack wherever it is; the elements above it stay open.
  void RemoveFromStack(const Element* element) {
    const int index = IndexInStack(element);
    if (index >= 0) open_.erase(open_.begin() + index);
  }

  bool HasHeadingInScope() const {
    return HasInScopeMatching(
        [](const Element* node) { return node->IsHtmlElement() && IsHeading(node->tag_name()); },
        Scope::kDefault);
  }

  // "there is a node in the stack of open elements that is not either a dd, dt,
  // li, optgroup, option, p, rb, rp, rt, rtc, tbody, td, tfoot, th, thead, tr,
  // the body element, or the html element" (</body> and </html> in body).
  bool HasUnexpectedNodeBeforeBodyEnd() const {
    for (const Element* node : open_) {
      if (!node->IsHtmlElement()) return true;
      if (!IsOneOf(node->tag_name(), {"dd", "dt", "li", "optgroup", "option", "p", "rb", "rp", "rt",
                                     "rtc", "tbody", "td", "tfoot", "th", "thead", "tr", "body",
                                     "html"})) {
        return true;
      }
    }
    return false;
  }

  int IndexInStack(const Element* element) const {
    for (std::size_t i = 0; i < open_.size(); ++i) {
      if (open_[i] == element) return static_cast<int>(i);
    }
    return -1;
  }

  int IndexInFormatting(const Element* element) const {
    for (std::size_t i = 0; i < afe_.size(); ++i) {
      if (afe_[i].element == element) return static_cast<int>(i);
    }
    return -1;
  }

  void PushFormatting(Element* element, const Token& token) {
    FormattingEntry entry;
    entry.element = element;
    entry.token = token;
    entry.token.type = TokenType::kStartTag;
    afe_.push_back(std::move(entry));
  }

  void PushMarker() {
    FormattingEntry entry;
    afe_.push_back(std::move(entry));
  }

  void ClearFormattingToLastMarker() {
    while (!afe_.empty()) {
      const bool marker = afe_.back().element == nullptr;
      afe_.pop_back();
      if (marker) return;
    }
  }

  void ReconstructActiveFormatting() {
    if (afe_.empty()) return;
    if (afe_.back().element == nullptr || IndexInStack(afe_.back().element) >= 0) return;
    std::size_t index = afe_.size() - 1;
    while (index > 0) {
      --index;
      if (afe_[index].element == nullptr || IndexInStack(afe_[index].element) >= 0) {
        ++index;
        break;
      }
    }
    for (; index < afe_.size(); ++index) {
      Element* created = InsertHtmlElement(afe_[index].token);
      if (created == nullptr) return;  // depth limit reached: keep the entries as they are
      afe_[index].element = created;
    }
  }

  // "Any other end tag" in body (WHATWG HTML Standard §13.2.6.4.7).
  void AnyOtherEndTag(const Token& token) {
    for (std::size_t i = open_.size(); i-- > 1;) {
      const Element* node = open_[i];
      if (IsHtmlElementNamed(node, token.name)) {
        GenerateImpliedEndTags(token.name);
        if (CurrentNode() != node) Error("unexpected-end-tag");
        while (open_.size() > i) open_.pop_back();
        return;
      }
      if (IsSpecialElement(node)) {
        Error("unexpected-end-tag");
        return;
      }
    }
  }

  // Adoption agency algorithm (WHATWG HTML Standard §13.2.6.4.7).
  void RunAdoptionAgency(const Token& token) {
    Element* current = CurrentNode();
    if (current != nullptr && IsHtmlElementNamed(current, token.name) &&
        IndexInFormatting(current) < 0) {
      PopCurrent();
      return;
    }
    for (int outer = 0; outer < 8; ++outer) {
      int formatting_index = -1;
      for (int i = static_cast<int>(afe_.size()) - 1; i >= 0; --i) {
        if (afe_[i].element == nullptr) break;
        if (afe_[i].element->tag_name() == token.name) {
          formatting_index = i;
          break;
        }
      }
      if (formatting_index < 0) {
        AnyOtherEndTag(token);
        return;
      }
      Element* formatting = afe_[formatting_index].element;
      const Token formatting_token = afe_[formatting_index].token;
      int stack_index = IndexInStack(formatting);
      if (stack_index < 0) {
        Error("adoption-agency-1.3");
        afe_.erase(afe_.begin() + formatting_index);
        return;
      }
      if (!HasNodeInScope(formatting, Scope::kDefault)) {
        Error("adoption-agency-1.4");
        return;
      }
      if (formatting != CurrentNode()) Error("adoption-agency-1.5");

      int furthest_index = -1;
      for (std::size_t i = static_cast<std::size_t>(stack_index) + 1; i < open_.size(); ++i) {
        if (IsSpecialElement(open_[i])) {
          furthest_index = static_cast<int>(i);
          break;
        }
      }
      if (furthest_index < 0) {
        while (open_.size() > static_cast<std::size_t>(stack_index)) open_.pop_back();
        afe_.erase(afe_.begin() + formatting_index);
        return;
      }

      Element* furthest = open_[furthest_index];
      Element* common_ancestor = open_[stack_index - 1];
      int bookmark = formatting_index;
      Element* last_node = furthest;
      int node_index = furthest_index;
      for (int inner = 1;; ++inner) {
        --node_index;
        if (node_index < 0) break;
        Element* node = open_[node_index];
        if (node == formatting) break;
        int node_afe = IndexInFormatting(node);
        if (inner > 3 && node_afe >= 0) {
          afe_.erase(afe_.begin() + node_afe);
          if (node_afe < bookmark) --bookmark;
          node_afe = -1;
        }
        if (node_afe < 0) {
          open_.erase(open_.begin() + node_index);
          continue;
        }
        std::unique_ptr<Element> clone = CreateElement(afe_[node_afe].token);
        Element* new_node = clone.get();
        afe_[node_afe].element = new_node;
        open_[node_index] = new_node;
        node = new_node;
        if (last_node == furthest) bookmark = node_afe + 1;
        // The new element is created with the common ancestor as its intended
        // parent. It is put there right away so that the tree owns it; the next
        // iteration moves it into its final position, and the step after the
        // loop re-inserts the last node at the appropriate place.
        InsertNodeAt(AdjustedLocation(AppropriatePlace(common_ancestor)), std::move(clone));
        if (std::unique_ptr<Node> detached = last_node->Detach()) {
          node->AppendChild(std::move(detached));
        }
        last_node = node;
      }

      // Insert the last node at the appropriate place under the common ancestor.
      if (std::unique_ptr<Node> detached = last_node->Detach()) {
        InsertNodeAt(AdjustedLocation(AppropriatePlace(common_ancestor)), std::move(detached));
      }

      // The new formatting element takes the furthest block's children and is
      // inserted at the adjusted insertion location given (furthestBlock, null).
      std::unique_ptr<Element> replacement = CreateElement(formatting_token);
      Element* new_formatting = replacement.get();
      while (furthest->first_child() != nullptr) {
        new_formatting->AppendChild(furthest->first_child()->Detach());
      }
      InsertNodeAt(AdjustedLocation(AppropriatePlace(furthest)), std::move(replacement));

      // Replace the formatting element in the list at the bookmark.
      const int formatting_afe = IndexInFormatting(formatting);
      if (formatting_afe >= 0) {
        afe_.erase(afe_.begin() + formatting_afe);
        if (formatting_afe < bookmark) --bookmark;
      }
      FormattingEntry entry;
      entry.element = new_formatting;
      entry.token = formatting_token;
      const std::size_t position =
          static_cast<std::size_t>(std::max(0, std::min(bookmark, static_cast<int>(afe_.size()))));
      afe_.insert(afe_.begin() + position, std::move(entry));

      // Replace the formatting element in the stack, immediately below the furthest block.
      const int formatting_stack = IndexInStack(formatting);
      if (formatting_stack >= 0) open_.erase(open_.begin() + formatting_stack);
      const int furthest_stack = IndexInStack(furthest);
      if (furthest_stack >= 0) {
        open_.insert(open_.begin() + furthest_stack + 1, new_formatting);
      } else {
        open_.push_back(new_formatting);
      }
    }
  }

  // "Reset the insertion mode appropriately" (WHATWG HTML Standard §13.2.4.1).
  void ResetInsertionMode() {
    bool last = false;
    const Element* node = CurrentNode();
    for (;;) {
      if (node == open_.front()) {
        last = true;
        if (fragment_context_ != nullptr) node = fragment_context_;
      }
      if (node == nullptr) {
        mode_ = Mode::kInBody;
        return;
      }
      if (!node->IsHtmlElement()) {
        if (last) {
          mode_ = Mode::kInBody;
          return;
        }
        const int index = IndexInStack(node);
        if (index <= 0) {
          mode_ = Mode::kInBody;
          return;
        }
        node = open_[static_cast<std::size_t>(index) - 1];
        continue;
      }
      const std::string& name = node->tag_name();
      if (!last && (name == "td" || name == "th")) {
        mode_ = Mode::kInCell;
        return;
      }
      if (name == "tr") {
        mode_ = Mode::kInRow;
        return;
      }
      if (name == "tbody" || name == "thead" || name == "tfoot") {
        mode_ = Mode::kInTableBody;
        return;
      }
      if (name == "caption") {
        mode_ = Mode::kInCaption;
        return;
      }
      if (name == "colgroup") {
        mode_ = Mode::kInColumnGroup;
        return;
      }
      if (name == "table") {
        mode_ = Mode::kInTable;
        return;
      }
      if (name == "template") {
        mode_ = template_modes_.empty() ? Mode::kInBody : template_modes_.back();
        return;
      }
      if (name == "head") {
        mode_ = last ? Mode::kInBody : Mode::kInHead;
        return;
      }
      if (name == "body") {
        mode_ = Mode::kInBody;
        return;
      }
      if (name == "frameset") {
        mode_ = Mode::kInFrameset;
        return;
      }
      if (name == "html") {
        mode_ = head_ == nullptr ? Mode::kBeforeHead : Mode::kAfterHead;
        return;
      }
      if (last) {
        mode_ = Mode::kInBody;
        return;
      }
      const int index = IndexInStack(node);
      if (index <= 0) {
        mode_ = Mode::kInBody;
        return;
      }
      node = open_[static_cast<std::size_t>(index) - 1];
    }
  }

  ParseOptions options_;
  std::unique_ptr<Document> document_;
  Tokenizer* tokenizer_ = nullptr;
  std::vector<Element*> open_;
  std::vector<FormattingEntry> afe_;
  std::vector<ParseError> errors_;
  Mode mode_ = Mode::kInitial;
  Mode original_mode_ = Mode::kInitial;
  Element* head_ = nullptr;
  Element* body_ = nullptr;
  // Form element pointer (WHATWG HTML Standard §13.2.4.4).
  Element* form_ = nullptr;
  bool frameset_ok_ = true;
  bool foster_parenting_ = false;
  bool ignore_next_newline_ = false;
  // Character tokens buffered by the "in table text" insertion mode.
  std::string pending_table_text_;
  // Stack of template insertion modes (WHATWG HTML Standard §13.2.4.2).
  std::vector<Mode> template_modes_;
  // Fragment parsing: the context element and the fragment that receives the
  // nodes inserted into the parser's root html element.
  const Element* fragment_context_ = nullptr;
  std::unique_ptr<DocumentFragment> fragment_;
  Element* root_element_ = nullptr;
  // Set when a foreign content rule asks for the next reprocessing to use the
  // HTML rules even if the dispatcher would choose foreign content again.
  bool force_html_next_ = false;
};

void EscapeText(std::string& out, std::string_view text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c == '&') {
      out += "&amp;";
    } else if (c == 0xC2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0xA0) {
      out += "&nbsp;";
      ++i;
    } else if (c == '<') {
      out += "&lt;";
    } else if (c == '>') {
      out += "&gt;";
    } else {
      out.push_back(static_cast<char>(c));
    }
  }
}

void EscapeAttributeValue(std::string& out, std::string_view value) {
  for (std::size_t i = 0; i < value.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(value[i]);
    if (c == '&') {
      out += "&amp;";
    } else if (c == 0xC2 && i + 1 < value.size() && static_cast<unsigned char>(value[i + 1]) == 0xA0) {
      out += "&nbsp;";
      ++i;
    } else if (c == '"') {
      out += "&quot;";
    } else {
      out.push_back(static_cast<char>(c));
    }
  }
}

void SerializeNode(const Node& node, std::string& out) {
  switch (node.type()) {
    case NodeType::kDocument:
    case NodeType::kDocumentFragment:
      for (const std::unique_ptr<Node>& child : node.children()) SerializeNode(*child, out);
      break;
    case NodeType::kDocumentType:
      out += "<!DOCTYPE ";
      out += static_cast<const DocumentType&>(node).name();
      out += '>';
      break;
    case NodeType::kComment:
      out += "<!--";
      out += static_cast<const Comment&>(node).data();
      out += "-->";
      break;
    case NodeType::kText: {
      const Node* parent = node.parent();
      bool raw = false;
      if (parent != nullptr && parent->type() == NodeType::kElement) {
        const Element& parent_element = static_cast<const Element&>(*parent);
        // "scripting is enabled for the node": noscript text is only literal
        // when the node's document has scripting enabled.
        const bool scripting = node.owner_document() == nullptr ||
                               node.owner_document()->scripting_enabled();
        raw = parent_element.IsHtmlElement() &&
              (parent_element.tag_name() == "noscript"
                   ? scripting
                   : IsRawTextElement(parent_element.tag_name()));
      }
      if (raw) {
        out += static_cast<const Text&>(node).data();
      } else {
        EscapeText(out, static_cast<const Text&>(node).data());
      }
      break;
    }
    case NodeType::kElement: {
      const Element& element = static_cast<const Element&>(node);
      const bool html = element.IsHtmlElement();
      out += '<';
      out += element.tag_name();
      for (const Attribute& attribute : element.attributes()) {
        out += ' ';
        out += attribute.QualifiedName();
        out += "=\"";
        EscapeAttributeValue(out, attribute.value);
        out += '"';
      }
      out += '>';
      // Only HTML elements can be void; a foreign element with the same name
      // (for example an SVG "col") is serialized with its end tag.
      if (html && IsVoidElement(element.tag_name())) break;
      if (html && element.tag_name() == "template" && element.template_content() != nullptr) {
        // A template element is serialized by serializing its template contents.
        for (const std::unique_ptr<Node>& child : element.template_content()->children()) {
          SerializeNode(*child, out);
        }
      } else {
        for (const std::unique_ptr<Node>& child : element.children()) SerializeNode(*child, out);
      }
      out += "</";
      out += element.tag_name();
      out += '>';
      break;
    }
  }
}

}  // namespace

bool IsVoidElement(std::string_view tag_name) {
  return IsOneOf(tag_name, {"area", "base", "basefont", "bgsound", "br", "col", "embed", "frame", "hr",
                            "img", "input", "keygen", "link", "meta", "param", "source", "track",
                            "wbr"});
}

bool IsRawTextElement(std::string_view tag_name) {
  return IsOneOf(tag_name, {"style", "script", "xmp", "iframe", "noembed", "noframes", "plaintext",
                            "noscript"});
}

ParseResult ParseDocument(std::string_view utf8, const ParseOptions& options) {
  TreeBuilder builder(options);
  return builder.Parse(utf8);
}

FragmentParseResult ParseFragment(std::string_view utf8, const Element& context,
                                  const ParseOptions& options) {
  TreeBuilder builder(options);
  return builder.ParseFragment(utf8, context);
}

std::string SerializeHtml(const Node& node) {
  std::string out;
  SerializeNode(node, out);
  return out;
}

}  // namespace ultra::engine::html
