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

void Dump(const Node& node, std::string& out) {
  switch (node.type()) {
    case NodeType::kDocument:
      out += "doc";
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
      out += element.tag_name();
      for (const Attribute& attribute : element.attributes()) {
        out += "[";
        AppendEscaped(attribute.name, out);
        out += "=";
        AppendEscaped(attribute.value, out);
        out += "]";
      }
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

}  // namespace

namespace {

void DumpDocument(std::string_view html) {
  ParseResult result = ParseDocument(html);
  std::string out;
  Dump(*result.document, out);
  std::printf("%s\n", out.c_str());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string_view(argv[1]) == "--batch") {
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
      DumpDocument(std::string_view(data).substr(offset, length));
      offset += length;
    }
    return 0;
  }
  for (int i = 1; i < argc; ++i) DumpDocument(argv[i]);
  return 0;
}
