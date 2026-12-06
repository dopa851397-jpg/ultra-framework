// Ultra Web Engine — DOM tree (W3C DOM Core subset).
//
// Ownership model: every node is owned by its parent through std::unique_ptr.
// Public handles are borrowed pointers that stay valid until the node is
// removed from its parent or an ancestor is destroyed. Removing a node hands
// ownership back to the caller (RemoveChild / Detach return unique_ptr), so a
// subtree can be moved between parents without copying.
//
// All strings are UTF-8. Tag and attribute names are stored as produced by the
// parser (ASCII-lowercased for HTML); no case folding happens on lookup.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ultra::engine::html {

enum class NodeType : std::uint8_t {
  kDocument = 1,
  kDocumentType = 2,
  kElement = 3,
  kText = 4,
  kComment = 5,
  kDocumentFragment = 6,
};

class Document;
class DocumentFragment;
class Element;

class Node {
 public:
  virtual ~Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  NodeType type() const { return type_; }
  // The document that owns this node. For a Document this is the document itself.
  Document* owner_document() const { return document_; }
  Node* parent() const { return parent_; }
  bool has_children() const { return !children_.empty(); }
  Node* first_child() const { return children_.empty() ? nullptr : children_.front().get(); }
  Node* last_child() const { return children_.empty() ? nullptr : children_.back().get(); }
  Node* next_sibling() const;
  Node* previous_sibling() const;
  const std::vector<std::unique_ptr<Node>>& children() const { return children_; }

  // --- Mutation (ownership moves into the tree; the returned pointer is borrowed) ---
  Node* AppendChild(std::unique_ptr<Node> child);
  // Inserts before `reference` (a child of this node); nullptr appends.
  Node* InsertBefore(std::unique_ptr<Node> child, Node* reference);
  // Removes `child` (must be a direct child) and returns ownership.
  std::unique_ptr<Node> RemoveChild(Node* child);
  // Removes this node from its parent and returns ownership (nullptr if no parent).
  std::unique_ptr<Node> Detach();
  void RemoveAllChildren();
  // Changes the owner document of this node and all its descendants
  // (DOM "adopt"). Template contents follow their template element.
  void AdoptInto(Document* document);

  virtual std::string NodeName() const = 0;
  virtual std::string NodeValue() const { return {}; }
  // deep == false clones only this node (no children).
  virtual Node* CloneNode(bool deep) const = 0;

 protected:
  explicit Node(NodeType type) : type_(type) {}

 private:
  friend class Element;
  virtual void SetOwnerDocument(Document* document);

  NodeType type_;
  Document* document_ = nullptr;
  Node* parent_ = nullptr;
  std::vector<std::unique_ptr<Node>> children_;
};

class Text final : public Node {
 public:
  explicit Text(std::string data) : Node(NodeType::kText), data_(std::move(data)) {}
  const std::string& data() const { return data_; }
  void SetData(std::string data) { data_ = std::move(data); }
  void AppendData(std::string_view more) { data_.append(more); }
  std::string NodeName() const override { return "#text"; }
  std::string NodeValue() const override { return data_; }
  Node* CloneNode(bool deep) const override;

 private:
  std::string data_;
};

class Comment final : public Node {
 public:
  explicit Comment(std::string data) : Node(NodeType::kComment), data_(std::move(data)) {}
  const std::string& data() const { return data_; }
  std::string NodeName() const override { return "#comment"; }
  std::string NodeValue() const override { return data_; }
  Node* CloneNode(bool deep) const override;

 private:
  std::string data_;
};

class DocumentType final : public Node {
 public:
  DocumentType(std::string name, std::string public_id, std::string system_id)
      : Node(NodeType::kDocumentType),
        name_(std::move(name)),
        public_id_(std::move(public_id)),
        system_id_(std::move(system_id)) {}
  const std::string& name() const { return name_; }
  const std::string& public_id() const { return public_id_; }
  const std::string& system_id() const { return system_id_; }
  std::string NodeName() const override { return "#documentType"; }
  Node* CloneNode(bool deep) const override;

 private:
  std::string name_;
  std::string public_id_;
  std::string system_id_;
};

// Element namespaces the HTML parser can create (WHATWG HTML Standard
// §13.2.6.5 "create an element for a token"). Everything the HTML rules create
// is in the HTML namespace; SVG and MathML come from foreign content.
enum class Namespace : std::uint8_t { kHtml, kSvg, kMathML };

// Attribute namespaces produced by "adjust foreign attributes". Attributes
// without a namespace are plain HTML attributes.
enum class AttributeNamespace : std::uint8_t { kNone, kXLink, kXml, kXmlns };

struct Attribute {
  // Local name (ASCII-lowercased by the tokenizer; SVG / MathML adjustments may
  // restore mixed case).
  std::string name;
  std::string value;
  // "" for attributes without a namespace, otherwise "xlink", "xml" or "xmlns".
  std::string prefix;
  AttributeNamespace ns = AttributeNamespace::kNone;
  // The name used by serialization and by HasAttribute / GetAttribute.
  std::string QualifiedName() const { return prefix.empty() ? name : prefix + ":" + name; }
};

class Element final : public Node {
 public:
  explicit Element(std::string tag_name, Namespace ns = Namespace::kHtml)
      : Node(NodeType::kElement), tag_name_(std::move(tag_name)), namespace_(ns) {}
  ~Element() override;  // defined in the .cpp: DocumentFragment is incomplete here

  const std::string& tag_name() const { return tag_name_; }
  Namespace namespace_uri() const { return namespace_; }
  bool IsHtmlElement() const { return namespace_ == Namespace::kHtml; }
  bool IsSvgElement() const { return namespace_ == Namespace::kSvg; }
  bool IsMathMlElement() const { return namespace_ == Namespace::kMathML; }

  const std::vector<Attribute>& attributes() const { return attributes_; }
  bool HasAttribute(std::string_view name) const { return FindAttribute(name) != nullptr; }
  // nullptr when the attribute is absent. `name` is the qualified name
  // ("xlink:href" for a namespaced attribute).
  const std::string* GetAttribute(std::string_view name) const { return FindAttribute(name); }
  // Replaces the first attribute with this name, or appends a new one.
  void SetAttribute(std::string name, std::string value);
  // Replaces the attribute with this namespace and local name, or appends one.
  void SetAttributeNs(AttributeNamespace ns, std::string prefix, std::string local_name,
                      std::string value);
  bool RemoveAttribute(std::string_view name);
  std::string id() const;
  // The class attribute split on ASCII whitespace (empty tokens removed).
  std::vector<std::string> class_list() const;
  bool HasClass(std::string_view token) const;

  // Template contents (HTML Standard §4.13.5): a DocumentFragment owned by the
  // template element. nullptr for every other element and for a template whose
  // contents were never needed.
  DocumentFragment* template_content() const { return content_.get(); }
  DocumentFragment* EnsureTemplateContent();

  std::string NodeName() const override { return tag_name_; }
  Node* CloneNode(bool deep) const override;

 private:
  friend class Node;
  const std::string* FindAttribute(std::string_view name) const;
  void SetOwnerDocument(Document* document) override;

  std::string tag_name_;
  Namespace namespace_;
  std::vector<Attribute> attributes_;
  std::unique_ptr<DocumentFragment> content_;
};

// Document compatibility mode (DOM Standard, "document mode"). The HTML parser
// sets it from the DOCTYPE (or its absence); tree construction consults it for
// the <table> start tag quirk.
enum class QuirksMode : std::uint8_t { kNoQuirks, kQuirks, kLimitedQuirks };

class DocumentFragment final : public Node {
 public:
  DocumentFragment() : Node(NodeType::kDocumentFragment) {}
  // The template element whose contents this fragment holds, or nullptr.
  Element* host() const { return host_; }
  std::string NodeName() const override { return "#document-fragment"; }
  Node* CloneNode(bool deep) const override;

 private:
  friend class Element;
  Element* host_ = nullptr;
};

class Document final : public Node {
 public:
  Document() : Node(NodeType::kDocument) {}
  Document* owner_document() const { return const_cast<Document*>(this); }
  // First element child (normally <html>), or nullptr.
  Element* document_element() const;
  // First <head> / <body> element inside the document element, or nullptr.
  Element* head() const;
  Element* body() const;
  Element* GetElementById(std::string_view id) const;
  // All descendants with this tag name in document order ("" or "*" matches every element).
  std::vector<Element*> GetElementsByTagName(std::string_view tag_name) const;

  QuirksMode quirks_mode() const { return quirks_mode_; }
  void set_quirks_mode(QuirksMode mode) { quirks_mode_ = mode; }

  // "Scripting is enabled for a node" (WHATWG HTML Standard §2.5): it decides
  // how <noscript> is parsed and how its text is serialized.
  bool scripting_enabled() const { return scripting_enabled_; }
  void set_scripting_enabled(bool enabled) { scripting_enabled_ = enabled; }

  std::string NodeName() const override { return "#document"; }
  Node* CloneNode(bool deep) const override;

 private:
  QuirksMode quirks_mode_ = QuirksMode::kNoQuirks;
  bool scripting_enabled_ = true;
};

// --- Tree helpers (document order) ---
Element* FirstElementChild(const Node* node);
Element* NextElementSibling(const Element* element);
// Concatenated text of all Text descendants (UTF-8).
std::string TextContent(const Node* node);
// Depth-first search for the first element satisfying `predicate` (pre-order).
template <typename Predicate>
Element* FindElement(const Node* root, Predicate&& predicate) {
  if (root == nullptr) return nullptr;
  for (const std::unique_ptr<Node>& child : root->children()) {
    if (child->type() == NodeType::kElement) {
      auto* element = static_cast<Element*>(child.get());
      if (predicate(*element)) return element;
      if (Element* found = FindElement(element, predicate)) return found;
    } else if (child->type() == NodeType::kDocumentFragment ||
               child->type() == NodeType::kDocument) {
      if (Element* found = FindElement(child.get(), predicate)) return found;
    }
  }
  return nullptr;
}

}  // namespace ultra::engine::html
