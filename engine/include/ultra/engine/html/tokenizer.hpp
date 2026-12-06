// Ultra Web Engine — HTML tokenizer (WHATWG HTML Standard §13.2.5).
//
// Independent implementation of the tokenization state machine: it consumes
// UTF-8 text and emits tokens (DOCTYPE / start tag / end tag / comment /
// character / EOF) to a TokenSink. The tree builder drives the tokenizer by
// switching its state for RCDATA / RAWTEXT / script data / PLAINTEXT elements.
//
// Character tokens are emitted one code point at a time (spec behaviour); the
// tree builder coalesces them into Text nodes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ultra/engine/html/dom.hpp"  // Attribute

namespace ultra::engine::html {

// Returned by input peeking when the end of the input stream is reached.
inline constexpr char32_t kEndOfInput = 0xFFFFFFFFu;

enum class TokenType : std::uint8_t {
  kDoctype,
  kStartTag,
  kEndTag,
  kComment,
  kCharacter,
  kEndOfFile,
};

struct Token {
  TokenType type = TokenType::kCharacter;
  // Tag name (ASCII-lowercased) or DOCTYPE name.
  std::string name;
  // Comment data, or the UTF-8 encoding of the single code point of a character token.
  std::string data;
  std::vector<Attribute> attributes;
  bool self_closing = false;
  // DOCTYPE only.
  std::string public_id;
  std::string system_id;
  bool force_quirks = false;
};

// A tokenizer/tree-construction parse error. `code` is a static string naming
// the error (for example "eof-in-tag"); `offset` is a code point offset.
struct ParseError {
  std::size_t offset = 0;
  const char* code = "";
};

class TokenSink {
 public:
  virtual ~TokenSink() = default;
  virtual void Emit(Token&& token) = 0;
  // "There is an adjusted current node and it is not an element in the HTML
  // namespace": decides whether "<![CDATA[" opens a CDATA section. The tree
  // builder overrides this; a standalone tokenizer answers false.
  virtual bool IsAdjustedCurrentNodeForeign() const { return false; }
};

// The subset of tokenizer states the tree builder needs to select directly.
// The remaining states are internal to the tokenizer.
enum class TokenizerState : std::uint8_t {
  kData,
  kRCDATA,
  kRAWTEXT,
  kScriptData,
  kPlaintext,
  kInternal,  // any other state; the tree builder never selects this
};

class Tokenizer {
 public:
  Tokenizer(std::string_view utf8, TokenSink& sink);

  // Tokenizes the whole input and emits an end-of-file token last.
  void Run();

  // Tree-builder controls.
  void SetState(TokenizerState state);
  // Name of the most recently emitted start tag ("" if none).
  const std::string& last_start_tag_name() const { return last_start_tag_name_; }
  // Current code point offset (used to locate tree construction errors).
  std::size_t position() const { return pos_; }

  const std::vector<ParseError>& errors() const { return errors_; }

 private:
  enum class State : std::uint8_t;

  void HandleEof();
  void HandleEndTagNameChar(char32_t c, State text_state);
  void EmitCodePoint(char32_t code_point);
  void EmitCharacterToken(char32_t code_point);
  void EmitCurrentTag();
  void EmitComment();
  void EmitDoctype();
  char32_t ResolveNumericReferenceCode();
  void StartAttribute();
  void FinishAttribute();
  void AppendToTagName(char32_t c);
  void AppendToAttributeName(char32_t c);
  void AppendToAttributeValue(char32_t c);
  void AppendToComment(char32_t c);
  void FlushRange(std::size_t from, std::size_t to);
  bool IsAppropriateEndTag() const;
  void Error(const char* code);
  void Consume(std::size_t count) { pos_ += count; }
  char32_t At(std::size_t ahead) const {
    return pos_ + ahead < input_.size() ? input_[pos_ + ahead] : kEndOfInput;
  }
  bool MatchAscii(std::string_view lower_case_word) const;
  bool MatchAsciiAt(std::size_t offset, std::string_view word) const;

  std::vector<char32_t> input_;
  std::size_t pos_ = 0;
  TokenSink& sink_;
  State state_;
  std::vector<ParseError> errors_;

  Token current_tag_;
  bool in_tag_ = false;
  Attribute current_attribute_;
  bool attribute_open_ = false;      // a current attribute exists and has not been appended yet
  bool in_attribute_value_ = false;  // EmitCodePoint appends to the attribute instead of emitting
  std::string comment_data_;
  Token doctype_;
  bool in_doctype_ = false;
  std::string temp_buffer_;
  std::string last_start_tag_name_;
  State return_state_;
  std::size_t char_ref_start_ = 0;
  bool ampersand_pending_ = false;  // "&" consumed by a character reference state is not emitted yet
  char32_t character_reference_code_ = 0;
};

// UTF-8 <-> code point helpers (exposed for tests and the serializer).
std::string Utf8Encode(char32_t code_point);
// Decodes UTF-8; malformed sequences become U+FFFD. Returns false if any
// sequence was malformed. CRLF and lone CR are normalized to LF.
bool Utf8Decode(std::string_view utf8, std::vector<char32_t>* out);

}  // namespace ultra::engine::html
