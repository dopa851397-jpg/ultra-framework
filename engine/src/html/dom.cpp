#include "ultra/engine/html/dom.hpp"

#include <algorithm>
#include <utility>

#include "ascii.hpp"

namespace ultra::engine::html {

Node::~Node() = default;

Node* Node::next_sibling() const {
  if (parent_ == nullptr) return nullptr;
  const auto& siblings = parent_->children_;
  for (std::size_t i = 0; i + 1 < siblings.size(); ++i) {
    if (siblings[i].get() == this) return siblings[i + 1].get();
  }
  return nullptr;
}

Node* Node::previous_sibling() const {
  if (parent_ == nullptr) return nullptr;
  const auto& siblings = parent_->children_;
  for (std::size_t i = 1; i < siblings.size(); ++i) {
    if (siblings[i].get() == this) return siblings[i - 1].get();
  }
  return nullptr;
}

void Node::SetOwnerDocument(Document* document) {
  if (type_ == NodeType::kDocument) return;  // a Document owns itself
  document_ = document;
  for (const std::unique_ptr<Node>& child : children_) child->SetOwnerDocument(document);
}

void Node::AdoptInto(Document* document) { SetOwnerDocument(document); }

Node* Node::AppendChild(std::unique_ptr<Node> child) {
  return InsertBefore(std::move(child), nullptr);
}

Node* Node::InsertBefore(std::unique_ptr<Node> child, Node* reference) {
  if (child == nullptr) return nullptr;
  if (child.get() == this || child->parent_ != nullptr) return nullptr;  // no cycles, no double parents
  for (Node* ancestor = this; ancestor != nullptr; ancestor = ancestor->parent_) {
    if (ancestor == child.get()) return nullptr;
  }
  Document* document = (type_ == NodeType::kDocument) ? static_cast<Document*>(this) : document_;
  child->SetOwnerDocument(document);
  Node* raw = child.get();
  if (reference == nullptr) {
    children_.push_back(std::move(child));
  } else {
    auto it = std::find_if(children_.begin(), children_.end(),
                           [reference](const std::unique_ptr<Node>& c) { return c.get() == reference; });
    if (it == children_.end()) return nullptr;  // reference is not a child: reject, do not append
    children_.insert(it, std::move(child));
  }
  raw->parent_ = this;
  return raw;
}

std::unique_ptr<Node> Node::RemoveChild(Node* child) {
  if (child == nullptr || child->parent_ != this) return nullptr;
  auto it = std::find_if(children_.begin(), children_.end(),
                         [child](const std::unique_ptr<Node>& c) { return c.get() == child; });
  if (it == children_.end()) return nullptr;
  std::unique_ptr<Node> removed = std::move(*it);
  children_.erase(it);
  removed->parent_ = nullptr;
  return removed;
}

std::unique_ptr<Node> Node::Detach() {
  return parent_ == nullptr ? nullptr : parent_->RemoveChild(this);
}

void Node::RemoveAllChildren() {
  for (std::unique_ptr<Node>& child : children_) child->parent_ = nullptr;
  children_.clear();
}

namespace {

// Copies the children of `source` into `target` (used by deep clones).
void CloneChildrenInto(const Node& source, Node& target) {
  for (const std::unique_ptr<Node>& child : source.children()) {
    target.AppendChild(std::unique_ptr<Node>(child->CloneNode(true)));
  }
}

}  // namespace

Node* Text::CloneNode(bool deep) const {
  auto* copy = new Text(data_);
  if (deep) CloneChildrenInto(*this, *copy);
  return copy;
}

Node* Comment::CloneNode(bool deep) const {
  auto* copy = new Comment(data_);
  if (deep) CloneChildrenInto(*this, *copy);
  return copy;
}

Node* DocumentType::CloneNode(bool deep) const {
  auto* copy = new DocumentType(name_, public_id_, system_id_);
  if (deep) CloneChildrenInto(*this, *copy);
  return copy;
}

Element::~Element() = default;

void Element::SetOwnerDocument(Document* document) {
  Node::SetOwnerDocument(document);
  if (content_ != nullptr) content_->SetOwnerDocument(document);
}

DocumentFragment* Element::EnsureTemplateContent() {
  if (content_ == nullptr) {
    content_ = std::make_unique<DocumentFragment>();
    content_->host_ = this;
    content_->SetOwnerDocument(document_);
  }
  return content_.get();
}

const std::string* Element::FindAttribute(std::string_view name) const {
  for (const Attribute& attribute : attributes_) {
    if (attribute.QualifiedName() == name) return &attribute.value;
  }
  return nullptr;
}

void Element::SetAttribute(std::string name, std::string value) {
  for (Attribute& attribute : attributes_) {
    if (attribute.ns == AttributeNamespace::kNone && attribute.name == name) {
      attribute.value = std::move(value);
      return;
    }
  }
  Attribute attribute;
  attribute.name = std::move(name);
  attribute.value = std::move(value);
  attributes_.push_back(std::move(attribute));
}

void Element::SetAttributeNs(AttributeNamespace ns, std::string prefix, std::string local_name,
                             std::string value) {
  for (Attribute& attribute : attributes_) {
    if (attribute.ns == ns && attribute.name == local_name) {
      attribute.value = std::move(value);
      return;
    }
  }
  Attribute attribute;
  attribute.name = std::move(local_name);
  attribute.value = std::move(value);
  attribute.prefix = std::move(prefix);
  attribute.ns = ns;
  attributes_.push_back(std::move(attribute));
}

bool Element::RemoveAttribute(std::string_view name) {
  auto it = std::find_if(attributes_.begin(), attributes_.end(),
                         [name](const Attribute& a) { return a.QualifiedName() == name; });
  if (it == attributes_.end()) return false;
  attributes_.erase(it);
  return true;
}

std::string Element::id() const {
  const std::string* value = GetAttribute("id");
  return value == nullptr ? std::string() : *value;
}

std::vector<std::string> Element::class_list() const {
  std::vector<std::string> tokens;
  const std::string* value = GetAttribute("class");
  if (value == nullptr) return tokens;
  std::size_t i = 0;
  while (i < value->size()) {
    while (i < value->size() && IsAsciiWhitespaceByte((*value)[i])) ++i;
    std::size_t start = i;
    while (i < value->size() && !IsAsciiWhitespaceByte((*value)[i])) ++i;
    if (i > start) tokens.emplace_back(value->substr(start, i - start));
  }
  return tokens;
}

bool Element::HasClass(std::string_view token) const {
  const std::vector<std::string> tokens = class_list();
  return std::find(tokens.begin(), tokens.end(), token) != tokens.end();
}

Node* Element::CloneNode(bool deep) const {
  auto* copy = new Element(tag_name_, namespace_);
  copy->attributes_ = attributes_;
  if (deep) {
    CloneChildrenInto(*this, *copy);
    if (content_ != nullptr) {
      DocumentFragment* fragment = copy->EnsureTemplateContent();
      CloneChildrenInto(*content_, *fragment);
    }
  }
  return copy;
}

Node* DocumentFragment::CloneNode(bool deep) const {
  auto* copy = new DocumentFragment();
  if (deep) CloneChildrenInto(*this, *copy);
  return copy;
}

Element* Document::document_element() const { return FirstElementChild(this); }

namespace {

Element* FirstChildElementNamed(const Node* parent, std::string_view name) {
  if (parent == nullptr) return nullptr;
  for (const std::unique_ptr<Node>& child : parent->children()) {
    if (child->type() == NodeType::kElement) {
      const Element* element = static_cast<const Element*>(child.get());
      if (element->IsHtmlElement() && element->tag_name() == name) {
        return static_cast<Element*>(child.get());
      }
    }
  }
  return nullptr;
}

}  // namespace

Element* Document::head() const {
  return FirstChildElementNamed(document_element(), "head");
}

Element* Document::body() const {
  return FirstChildElementNamed(document_element(), "body");
}

Element* Document::GetElementById(std::string_view id) const {
  return FindElement(this, [id](const Element& e) { return e.id() == id; });
}

std::vector<Element*> Document::GetElementsByTagName(std::string_view tag_name) const {
  std::vector<Element*> result;
  const bool match_all = tag_name.empty() || tag_name == "*";
  // Iterative pre-order walk (children pushed in reverse so they pop in document
  // order) so that deep trees cannot overflow the C++ stack.
  std::vector<const Node*> stack;
  stack.push_back(this);
  while (!stack.empty()) {
    const Node* node = stack.back();
    stack.pop_back();
    for (auto it = node->children().rbegin(); it != node->children().rend(); ++it) {
      const Node* child = it->get();
      if (child->type() == NodeType::kElement) {
        auto* element = static_cast<Element*>(const_cast<Node*>(child));
        if (match_all || element->tag_name() == tag_name) result.push_back(element);
      }
      stack.push_back(child);
    }
  }
  return result;
}

Node* Document::CloneNode(bool deep) const {
  auto* copy = new Document();
  copy->set_quirks_mode(quirks_mode_);
  if (deep) CloneChildrenInto(*this, *copy);
  return copy;
}

Element* FirstElementChild(const Node* node) {
  if (node == nullptr) return nullptr;
  for (const std::unique_ptr<Node>& child : node->children()) {
    if (child->type() == NodeType::kElement) return static_cast<Element*>(child.get());
  }
  return nullptr;
}

Element* NextElementSibling(const Element* element) {
  if (element == nullptr) return nullptr;
  for (Node* sibling = element->next_sibling(); sibling != nullptr; sibling = sibling->next_sibling()) {
    if (sibling->type() == NodeType::kElement) return static_cast<Element*>(sibling);
  }
  return nullptr;
}

std::string TextContent(const Node* node) {
  std::string out;
  if (node == nullptr) return out;
  std::vector<const Node*> stack;
  stack.push_back(node);
  while (!stack.empty()) {
    const Node* current = stack.back();
    stack.pop_back();
    if (current->type() == NodeType::kText) {
      out.append(static_cast<const Text*>(current)->data());
      continue;
    }
    // Push in reverse so that children are visited in document order.
    const std::vector<std::unique_ptr<Node>>& children = current->children();
    for (auto it = children.rbegin(); it != children.rend(); ++it) stack.push_back(it->get());
  }
  return out;
}

}  // namespace ultra::engine::html
