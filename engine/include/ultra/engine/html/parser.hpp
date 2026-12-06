// Ultra Web Engine — HTML parser (tree construction) and DOM serializer.
//
// The parser drives the tokenizer and builds a Document following the WHATWG
// HTML tree construction algorithm. It implements the document structure modes
// (initial / before html / before head / in head / after head / in body / text /
// after body / after after body), the frameset modes (in frameset / after
// frameset / after after frameset) and every table mode (in table, in table
// text, in caption, in column group, in table body, in row, in cell), including
// foster parenting, the adoption agency algorithm and the form element pointer.
// Select content is handled by the "in body" rules, as the current standard
// prescribes.
//
// Known gaps: template contents and the "in template" mode, foreign content
// (SVG / MathML), fragment parsing, and <noscript> in the head when scripting is
// disabled (the parser always assumes scripting is enabled).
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
};

struct ParseResult {
  std::unique_ptr<Document> document;
  // Tokenizer and tree construction parse errors, in the order they occurred.
  std::vector<ParseError> errors;
};

// Parses a complete HTML document. Never returns a null document.
ParseResult ParseDocument(std::string_view utf8, const ParseOptions& options = {});

// Serializes a node and its descendants using the HTML fragment serialization
// algorithm (void elements have no end tag, raw text elements are not escaped,
// text and attribute values are escaped).
std::string SerializeHtml(const Node& node);

// Element name predicates shared with the serializer and tests.
bool IsVoidElement(std::string_view tag_name);
bool IsRawTextElement(std::string_view tag_name);

}  // namespace ultra::engine::html
