// Ultra Web Engine — development tool: parses HTML documents and prints a
// compact tree dump (one line per document). Used by
// tools/engine/difftest_html.py for differential testing against a reference parser.
//
// Usage:
//   html_dump '<p>one</p>' '<p>two</p>'   one document per command-line argument
//   html_dump --batch samples.bin         length-prefixed records (u32 LE length + bytes),
//                                         which also allows NUL bytes inside the samples
//
// Dump format (tools/engine/difftest_html.js prints the same format):
//   doc(<!--comment-->,!doctype(html),html[attr=value](head,body(#text)))
// Text, comment and attribute values are escaped: backslash, \n, \r and \t.
// Foreign elements are prefixed with their namespace ("svg:", "math:") and
// namespaced attributes use their qualified name ("xlink:href"). A template
// element lists the children of its template contents.
//
// Extra modes:
//   html_dump --no-scripting <html>...        parse with scripting disabled (<noscript> is markup)
//   html_dump --batch-no-scripting samples.bin
//   html_dump --fragment <context-tag> <html>...
//   html_dump --batch-fragment <context-tag> samples.bin
// parse the samples as HTML fragments with the given context element (an HTML
// element unless the tag is written as "svg:tag" or "math:tag") and print the
// fragment's dump (no "doc" wrapper).
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ultra/engine/html/parser.hpp"

using namespace ultra::engine::html;

namespace {

void AppendEscaped(std::string_view text, std::string& out) {
  for (char c : text) {
    switch (c) {
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default: out.push_back(c); break;
    }
  }
}

void Dump(const Node& node, std::string& out);

void DumpChildren(const Node& node, std::string& out) {
  if (!node.has_children()) return;
  out += "(";
  bool first = true;
  for (const std::unique_ptr<Node>& child : node.children()) {
    if (!first) out += ",";
    first = false;
    Dump(*child, out);
  }
  out += ")";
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
      out += "!doctype(";
      AppendEscaped(static_cast<const DocumentType&>(node).name(), out);
      out += ")";
      return;
    case NodeType::kComment:
      out += "<!--";
      AppendEscaped(static_cast<const Comment&>(node).data(), out);
      out += "-->";
      return;
    case NodeType::kText:
      out += "#";
      AppendEscaped(static_cast<const Text&>(node).data(), out);
      return;
    case NodeType::kElement: {
      const Element& element = static_cast<const Element&>(node);
      switch (element.namespace_uri()) {
        case Namespace::kHtml: break;
        case Namespace::kSvg: out += "svg:"; break;
        case Namespace::kMathML: out += "math:"; break;
      }
      out += element.tag_name();
      for (const Attribute& attribute : element.attributes()) {
        out += "[";
        AppendEscaped(attribute.QualifiedName(), out);
        out += "=";
        AppendEscaped(attribute.value, out);
        out += "]";
      }
      // A template element is represented by its template contents.
      if (element.IsHtmlElement() && element.tag_name() == "template" &&
          element.template_content() != nullptr) {
        DumpChildren(*element.template_content(), out);
        return;
      }
      break;
    }
  }
  DumpChildren(node, out);
}

}  // namespace

namespace {

void DumpDocument(std::string_view html, bool scripting = true) {
  ParseOptions options;
  options.scripting = scripting;
  ParseResult result = ParseDocument(html, options);
  std::string out;
  Dump(*result.document, out);
  std::printf("%s\n", out.c_str());
}

std::unique_ptr<Element> MakeContext(std::string_view spec) {
  Namespace ns = Namespace::kHtml;
  if (spec.substr(0, 4) == "svg:") {
    ns = Namespace::kSvg;
    spec.remove_prefix(4);
  } else if (spec.substr(0, 5) == "math:") {
    ns = Namespace::kMathML;
    spec.remove_prefix(5);
  }
  if (spec.empty()) return nullptr;
  return std::make_unique<Element>(std::string(spec), ns);
}

void DumpFragment(std::string_view html, const Element& context, bool scripting) {
  ParseOptions options;
  options.scripting = scripting;
  FragmentParseResult result = ParseFragment(html, context, options);
  std::string out;
  DumpChildren(*result.fragment, out);
  std::printf("%s\n", out.c_str());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && (std::string_view(argv[1]) == "--batch" ||
                    std::string_view(argv[1]) == "--batch-no-scripting")) {
    const bool scripting = std::string_view(argv[1]) == "--batch";
    std::ifstream in(argv[2], std::ios::binary);
    if (!in) {
      std::fprintf(stderr, "html_dump: cannot read %s\n", argv[2]);
      return 2;
    }
    const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::size_t offset = 0;
    while (offset + 4 <= data.size()) {
      std::uint32_t length = 0;
      for (int i = 0; i < 4; ++i) {
        length |= static_cast<std::uint32_t>(static_cast<unsigned char>(data[offset + i])) << (8 * i);
      }
      offset += 4;
      if (offset + length > data.size()) {
        std::fprintf(stderr, "html_dump: truncated record at offset %zu\n", offset);
        return 2;
      }
      DumpDocument(std::string_view(data).substr(offset, length), scripting);
      offset += length;
    }
    return 0;
  }
  if (argc >= 4 && (std::string_view(argv[1]) == "--fragment" ||
                    std::string_view(argv[1]) == "--batch-fragment")) {
    const bool batch = std::string_view(argv[1]) == "--batch-fragment";
    std::unique_ptr<Element> context = MakeContext(argv[2]);
    if (context == nullptr) {
      std::fprintf(stderr, "html_dump: invalid context element %s\n", argv[2]);
      return 2;
    }
    if (batch) {
      std::ifstream in(argv[3], std::ios::binary);
      if (!in) {
        std::fprintf(stderr, "html_dump: cannot read %s\n", argv[3]);
        return 2;
      }
      const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      std::size_t offset = 0;
      while (offset + 4 <= data.size()) {
        std::uint32_t length = 0;
        for (int i = 0; i < 4; ++i) {
          length |= static_cast<std::uint32_t>(static_cast<unsigned char>(data[offset + i])) << (8 * i);
        }
        offset += 4;
        if (offset + length > data.size()) {
          std::fprintf(stderr, "html_dump: truncated record at offset %zu\n", offset);
          return 2;
        }
        DumpFragment(std::string_view(data).substr(offset, length), *context, true);
        offset += length;
      }
      return 0;
    }
    for (int i = 3; i < argc; ++i) DumpFragment(argv[i], *context, true);
    return 0;
  }
  if (argc >= 3 && std::string_view(argv[1]) == "--no-scripting") {
    for (int i = 2; i < argc; ++i) DumpDocument(argv[i], false);
    return 0;
  }
  for (int i = 1; i < argc; ++i) DumpDocument(argv[i]);
  return 0;
}
