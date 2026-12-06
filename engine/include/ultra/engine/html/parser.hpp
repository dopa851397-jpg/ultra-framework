// Ultra Web Engine — HTML parser (tree construction) and DOM serializer.
//
// The parser drives the tokenizer and builds a Document following the WHATWG
// HTML tree construction algorithm (revision 725b6445, 2026-12-05):
//   - the document structure modes (initial / before html / before head /
//     in head / in head noscript / after head / in body / text / after body /
//     after after body),
//   - the frameset modes (in frameset / after frameset / after after frameset),
//   - every table mode (in table, in table text, in caption, in column group,
//     in table body, in row, in cell),
//   - "in template" with the stack of template insertion modes and template
//     contents,
//   - foreign content (SVG / MathML) with the adjusted current node, the
//     integration points and the attribute / tag name adjustments,
//   - foster parenting, the adoption agency algorithm and the form element
//     pointer.
// Select content is handled by the "in body" rules, as the current standard
// prescribes (there are no "in select" modes).
//
// Not implemented: declarative shadow roots, the template `for` content
// patching attribute, the streaming / sanitizer hooks of the current spec, and
// script execution.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ultra/engine/html/dom.hpp"
#include "ultra/engine/html/tokenizer.hpp"

namespace ultra::engine::html {

struct ParseOptions {
  // Maximum number of simultaneously open elements. Start tags beyond this
  // depth are not inserted (parse error) and parsing continues, which keeps
  // hostile input from exhausting memory or the C++ stack.
  std::size_t max_depth = 512;
  // Scripting flag. With scripting enabled <noscript> is raw text; with
  // scripting disabled it is parsed as markup ("in head noscript" mode).
  bool scripting = true;
};

struct ParseResult {
  std::unique_ptr<Document> document;
  // Tokenizer and tree construction parse errors, in the order they occurred.
  std::vector<ParseError> errors;
};

struct FragmentParseResult {
  std::unique_ptr<DocumentFragment> fragment;
  std::vector<ParseError> errors;
};

// Parses a complete HTML document. Never returns a null document.
ParseResult ParseDocument(std::string_view utf8, const ParseOptions& options = {});

// HTML fragment parsing algorithm: parses `utf8` as the contents of `context`.
// The returned fragment holds the parsed nodes (template contents stay inside
// their template elements); they are adopted into the context element's
// document. `context` is only read and may be a standalone element.
FragmentParseResult ParseFragment(std::string_view utf8, const Element& context,
                                  const ParseOptions& options = {});

// Serializes a node and its descendants using the HTML fragment serialization
// algorithm (void elements have no end tag, raw text elements are not escaped,
// text and attribute values are escaped, template contents are serialized in
// place of a template's children, namespaced attributes keep their prefix).
std::string SerializeHtml(const Node& node);

// Element name predicates shared with the serializer and tests. They only
// consider HTML elements; foreign elements are never void or raw text.
bool IsVoidElement(std::string_view tag_name);
bool IsRawTextElement(std::string_view tag_name);

}  // namespace ultra::engine::html
