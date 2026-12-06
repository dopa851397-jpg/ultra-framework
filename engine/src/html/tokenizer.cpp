#include "ultra/engine/html/tokenizer.hpp"

#include <algorithm>
#include <utility>

#include "ascii.hpp"

namespace ultra::engine::html {

namespace {

struct EntityEntry {
  const char* name;
  char32_t first;
  char32_t second;
  std::uint8_t count;
};

#include "entity_table.inc"

const EntityEntry* FindEntity(std::string_view name) {
  const EntityEntry* begin = kEntityTable;
  const EntityEntry* end = kEntityTable + kEntityCount;
  const EntityEntry* it = std::lower_bound(
      begin, end, name,
      [](const EntityEntry& entry, std::string_view value) { return std::string_view(entry.name) < value; });
  if (it != end && name == std::string_view(it->name)) return it;
  return nullptr;
}

std::uint32_t HexValue(char32_t c) {
  if (c >= '0' && c <= '9') return static_cast<std::uint32_t>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<std::uint32_t>(c - 'a' + 10);
  return static_cast<std::uint32_t>(c - 'A' + 10);
}

bool IsNoncharacter(char32_t c) {
  return (c >= 0xFDD0 && c <= 0xFDEF) || (c & 0xFFFEu) == 0xFFFEu;
}

bool IsControl(char32_t c) { return c <= 0x1F || (c >= 0x7F && c <= 0x9F); }

// Windows-1252 replacements applied to numeric references in 0x80..0x9F
// (WHATWG HTML Standard, "numeric character reference end state").
char32_t Windows1252(char32_t c) {
  switch (c) {
    case 0x80: return 0x20AC;
    case 0x82: return 0x201A;
    case 0x83: return 0x0192;
    case 0x84: return 0x201E;
    case 0x85: return 0x2026;
    case 0x86: return 0x2020;
    case 0x87: return 0x2021;
    case 0x88: return 0x02C6;
    case 0x89: return 0x2030;
    case 0x8A: return 0x0160;
    case 0x8B: return 0x2039;
    case 0x8C: return 0x0152;
    case 0x8E: return 0x017D;
    case 0x91: return 0x2018;
    case 0x92: return 0x2019;
    case 0x93: return 0x201C;
    case 0x94: return 0x201D;
    case 0x95: return 0x2022;
    case 0x96: return 0x2013;
    case 0x97: return 0x2014;
    case 0x98: return 0x02DC;
    case 0x99: return 0x2122;
    case 0x9A: return 0x0161;
    case 0x9B: return 0x203A;
    case 0x9C: return 0x0153;
    case 0x9E: return 0x017E;
    case 0x9F: return 0x0178;
    default: return c;
  }
}

}  // namespace

enum class Tokenizer::State : std::uint8_t {
  kData,
  kRCDATA,
  kRAWTEXT,
  kScriptData,
  kPlaintext,
  kTagOpen,
  kEndTagOpen,
  kTagName,
  kRCDATALessThanSign,
  kRCDATAEndTagOpen,
  kRCDATAEndTagName,
  kRAWTEXTLessThanSign,
  kRAWTEXTEndTagOpen,
  kRAWTEXTEndTagName,
  kScriptDataLessThanSign,
  kScriptDataEndTagOpen,
  kScriptDataEndTagName,
  kScriptDataEscapeStart,
  kScriptDataEscapeStartDash,
  kScriptDataEscaped,
  kScriptDataEscapedDash,
  kScriptDataEscapedDashDash,
  kScriptDataEscapedLessThanSign,
  kScriptDataEscapedEndTagOpen,
  kScriptDataEscapedEndTagName,
  kScriptDataDoubleEscapeStart,
  kScriptDataDoubleEscaped,
  kScriptDataDoubleEscapedDash,
  kScriptDataDoubleEscapedDashDash,
  kScriptDataDoubleEscapedLessThanSign,
  kScriptDataDoubleEscapeEnd,
  kBeforeAttributeName,
  kAttributeName,
  kAfterAttributeName,
  kBeforeAttributeValue,
  kAttributeValueDoubleQuoted,
  kAttributeValueSingleQuoted,
  kAttributeValueUnquoted,
  kAfterAttributeValueQuoted,
  kSelfClosingStartTag,
  kBogusComment,
  kMarkupDeclarationOpen,
  kCdataSection,
  kCdataSectionBracket,
  kCdataSectionEnd,
  kCommentStart,
  kCommentStartDash,
  kComment,
  kCommentLessThanSign,
  kCommentLessThanSignBang,
  kCommentLessThanSignBangDash,
  kCommentLessThanSignBangDashDash,
  kCommentEndDash,
  kCommentEnd,
  kCommentEndBang,
  kDoctype,
  kBeforeDoctypeName,
  kDoctypeName,
  kAfterDoctypeName,
  kAfterDoctypePublicKeyword,
  kBeforeDoctypePublicIdentifier,
  kDoctypePublicIdentifierDoubleQuoted,
  kDoctypePublicIdentifierSingleQuoted,
  kAfterDoctypePublicIdentifier,
  kBetweenDoctypePublicAndSystemIdentifiers,
  kAfterDoctypeSystemKeyword,
  kBeforeDoctypeSystemIdentifier,
  kDoctypeSystemIdentifierDoubleQuoted,
  kDoctypeSystemIdentifierSingleQuoted,
  kAfterDoctypeSystemIdentifier,
  kBogusDoctype,
  kNamedCharacterReference,
  kAmbiguousAmpersand,
  kNumericCharacterReferenceStart,
  kHexadecimalCharacterReferenceStart,
  kDecimalCharacterReferenceStart,
  kHexadecimalCharacterReference,
  kDecimalCharacterReference,
  kNumericCharacterReferenceEnd,
};

std::string Utf8Encode(char32_t code_point) {
  if (code_point > 0x10FFFF || (code_point >= 0xD800 && code_point <= 0xDFFF)) code_point = 0xFFFD;
  std::string out;
  if (code_point < 0x80) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
  return out;
}

bool Utf8Decode(std::string_view utf8, std::vector<char32_t>* out) {
  bool ok = true;
  out->clear();
  out->reserve(utf8.size());
  std::size_t i = 0;
  while (i < utf8.size()) {
    const unsigned char lead = static_cast<unsigned char>(utf8[i]);
    if (lead < 0x80) {
      out->push_back(lead);
      ++i;
      continue;
    }
    // Expected sequence length, the allowed range of the second byte (the
    // Encoding Standard's lower / upper boundary) and the lead byte payload.
    std::size_t length = 0;
    unsigned char lower = 0x80;
    unsigned char upper = 0xBF;
    char32_t code_point = 0;
    if (lead >= 0xC2 && lead <= 0xDF) {
      length = 2;
      code_point = lead & 0x1Fu;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      length = 3;
      code_point = lead & 0x0Fu;
      if (lead == 0xE0) lower = 0xA0;  // reject overlong forms
      if (lead == 0xED) upper = 0x9F;  // reject surrogates
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      length = 4;
      code_point = lead & 0x07u;
      if (lead == 0xF0) lower = 0x90;  // reject overlong forms
      if (lead == 0xF4) upper = 0x8F;  // reject code points above U+10FFFF
    } else {
      // 0x80..0xC1 and 0xF5..0xFF can never start a well-formed sequence.
      out->push_back(0xFFFD);
      ++i;
      ok = false;
      continue;
    }
    // Consume the maximal subpart: the following bytes that can still be part
    // of a well-formed sequence. An ill-formed sequence yields exactly one
    // U+FFFD, as required by the Encoding Standard decoder.
    std::size_t consumed = 1;
    bool valid = true;
    for (std::size_t k = 1; k < length; ++k) {
      if (i + k >= utf8.size()) {
        valid = false;  // truncated by the end of the input
        break;
      }
      const unsigned char byte = static_cast<unsigned char>(utf8[i + k]);
      if (byte < (k == 1 ? lower : 0x80) || byte > (k == 1 ? upper : 0xBF)) {
        valid = false;
        break;
      }
      code_point = (code_point << 6) | (byte & 0x3Fu);
      ++consumed;
    }
    out->push_back(valid ? code_point : 0xFFFD);
    if (!valid) ok = false;
    i += consumed;
  }
  // Input stream preprocessing: CRLF and lone CR become LF.
  std::size_t write = 0;
  for (std::size_t read = 0; read < out->size(); ++read) {
    char32_t c = (*out)[read];
    if (c == '\r') {
      if (read + 1 < out->size() && (*out)[read + 1] == '\n') ++read;
      c = '\n';
    }
    (*out)[write++] = c;
  }
  out->resize(write);
  return ok;
}

Tokenizer::Tokenizer(std::string_view utf8, TokenSink& sink) : sink_(sink), state_(State::kData) {
  Utf8Decode(utf8, &input_);
}

void Tokenizer::SetState(TokenizerState state) {
  switch (state) {
    case TokenizerState::kData: state_ = State::kData; break;
    case TokenizerState::kRCDATA: state_ = State::kRCDATA; break;
    case TokenizerState::kRAWTEXT: state_ = State::kRAWTEXT; break;
    case TokenizerState::kScriptData: state_ = State::kScriptData; break;
    case TokenizerState::kPlaintext: state_ = State::kPlaintext; break;
    case TokenizerState::kInternal: break;  // leave the internal state untouched
  }
}

void Tokenizer::Error(const char* code) {
  errors_.push_back(ParseError{std::min(pos_, input_.size()), code});
}

void Tokenizer::EmitCharacterToken(char32_t code_point) {
  Token token;
  token.type = TokenType::kCharacter;
  token.data = Utf8Encode(code_point);
  sink_.Emit(std::move(token));
}

void Tokenizer::EmitCodePoint(char32_t code_point) {
  if (in_attribute_value_) {
    AppendToAttributeValue(code_point);
  } else {
    EmitCharacterToken(code_point);
  }
}

void Tokenizer::FlushRange(std::size_t from, std::size_t to) {
  for (std::size_t i = from; i < to && i < input_.size(); ++i) EmitCodePoint(input_[i]);
}

void Tokenizer::AppendToTagName(char32_t c) { current_tag_.name += Utf8Encode(c); }
void Tokenizer::AppendToAttributeName(char32_t c) { current_attribute_.name += Utf8Encode(c); }
void Tokenizer::AppendToAttributeValue(char32_t c) { current_attribute_.value += Utf8Encode(c); }
void Tokenizer::AppendToComment(char32_t c) { comment_data_ += Utf8Encode(c); }

void Tokenizer::StartAttribute() {
  FinishAttribute();  // an attribute without a value (for example "b" in "b c") ends here
  current_attribute_ = Attribute{};
  attribute_open_ = true;
}

void Tokenizer::FinishAttribute() {
  if (!in_tag_ || !attribute_open_) return;
  attribute_open_ = false;
  for (const Attribute& existing : current_tag_.attributes) {
    if (existing.name == current_attribute_.name) return;  // duplicate attribute: first one wins
  }
  current_tag_.attributes.push_back(current_attribute_);
}

void Tokenizer::EmitCurrentTag() {
  FinishAttribute();
  if (current_tag_.type == TokenType::kStartTag) last_start_tag_name_ = current_tag_.name;
  sink_.Emit(std::move(current_tag_));
  current_tag_ = Token{};
  in_tag_ = false;
}

void Tokenizer::EmitComment() {
  Token token;
  token.type = TokenType::kComment;
  token.data = std::move(comment_data_);
  comment_data_.clear();
  sink_.Emit(std::move(token));
}

void Tokenizer::EmitDoctype() {
  sink_.Emit(std::move(doctype_));
  doctype_ = Token{};
  in_doctype_ = false;
}

char32_t Tokenizer::ResolveNumericReferenceCode() {
  char32_t code = character_reference_code_;
  if (code == 0) {
    Error("null-character-reference");
    return 0xFFFD;
  }
  if (code > 0x10FFFF) {
    Error("character-reference-outside-unicode-range");
    return 0xFFFD;
  }
  if (code >= 0xD800 && code <= 0xDFFF) {
    Error("surrogate-character-reference");
    return 0xFFFD;
  }
  if (IsNoncharacter(code)) {
    Error("noncharacter-character-reference");
    return code;
  }
  if (code == 0x0D || (IsControl(code) && !IsAsciiWhitespace(code))) {
    Error("control-character-reference");
    // The C1 controls 0x80..0x9F are replaced through the Windows-1252 table.
    if (code >= 0x80 && code <= 0x9F) return Windows1252(code);
    return code;
  }
  return code;
}

bool Tokenizer::IsAppropriateEndTag() const {
  return in_tag_ && current_tag_.type == TokenType::kEndTag &&
         current_tag_.name == last_start_tag_name_;
}

bool Tokenizer::MatchAscii(std::string_view lower_case_word) const {
  if (pos_ + lower_case_word.size() > input_.size()) return false;
  for (std::size_t i = 0; i < lower_case_word.size(); ++i) {
    if (ToAsciiLower(input_[pos_ + i]) != static_cast<char32_t>(lower_case_word[i])) return false;
  }
  return true;
}

// Case-sensitive match at a fixed offset from the current position ("[CDATA[").
bool Tokenizer::MatchAsciiAt(std::size_t offset, std::string_view word) const {
  if (pos_ + offset + word.size() > input_.size()) return false;
  for (std::size_t i = 0; i < word.size(); ++i) {
    if (input_[pos_ + offset + i] != static_cast<char32_t>(word[i])) return false;
  }
  return true;
}

// Shared logic of the RCDATA / RAWTEXT / script data "end tag name" states.
// Consumes `c` when it continues an appropriate end tag; otherwise flushes
// "</" plus the buffered name and reconsumes it in `text_state`.
void Tokenizer::HandleEndTagNameChar(char32_t c, State text_state) {
  if (IsAsciiAlpha(c)) {
    AppendToTagName(ToAsciiLower(c));
    temp_buffer_ += Utf8Encode(c);
    ++pos_;
    return;
  }
  if (IsAppropriateEndTag()) {
    if (IsAsciiWhitespace(c)) {
      ++pos_;
      state_ = State::kBeforeAttributeName;
      return;
    }
    if (c == '/') {
      ++pos_;
      state_ = State::kSelfClosingStartTag;
      return;
    }
    if (c == '>') {
      ++pos_;
      state_ = State::kData;
      EmitCurrentTag();
      return;
    }
  }
  // Anything else: emit "<", "/" and the buffered characters, then reconsume.
  EmitCharacterToken('<');
  EmitCharacterToken('/');
  for (char buffered : temp_buffer_) EmitCharacterToken(static_cast<unsigned char>(buffered));
  temp_buffer_.clear();
  state_ = text_state;  // reconsume
}

void Tokenizer::Run() {
  for (;;) {
    if (pos_ >= input_.size()) {
      HandleEof();
      return;
    }
    const char32_t c = input_[pos_];
    switch (state_) {
      case State::kData:
        if (c == '&') {
          char_ref_start_ = pos_;
          return_state_ = State::kData;
          in_attribute_value_ = false;
          ++pos_;
          state_ = State::kNamedCharacterReference;
        } else if (c == '<') {
          ++pos_;
          state_ = State::kTagOpen;
        } else if (c == 0) {
          // The data state emits U+0000 as-is; tree construction ignores NUL
          // character tokens (WHATWG HTML Standard, "Data state").
          Error("unexpected-null-character");
          EmitCharacterToken(c);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kRCDATA:
        if (c == '&') {
          char_ref_start_ = pos_;
          return_state_ = State::kRCDATA;
          in_attribute_value_ = false;
          ++pos_;
          state_ = State::kNamedCharacterReference;
        } else if (c == '<') {
          ++pos_;
          state_ = State::kRCDATALessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kRAWTEXT:
        if (c == '<') {
          ++pos_;
          state_ = State::kRAWTEXTLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kScriptData:
        if (c == '<') {
          ++pos_;
          state_ = State::kScriptDataLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kPlaintext:
        if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
        } else {
          EmitCharacterToken(c);
        }
        ++pos_;
        break;

      case State::kTagOpen:
        if (c == '!') {
          ++pos_;
          state_ = State::kMarkupDeclarationOpen;
        } else if (c == '/') {
          ++pos_;
          state_ = State::kEndTagOpen;
        } else if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kStartTag;
          in_tag_ = true;
          state_ = State::kTagName;  // reconsume
        } else if (c == '?') {
          Error("unexpected-question-mark-instead-of-tag-name");
          comment_data_.clear();
          state_ = State::kBogusComment;  // reconsume
        } else {
          Error("invalid-first-character-of-tag-name");
          EmitCharacterToken('<');
          state_ = State::kData;  // reconsume
        }
        break;

      case State::kEndTagOpen:
        if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kEndTag;
          in_tag_ = true;
          state_ = State::kTagName;  // reconsume
        } else if (c == '>') {
          Error("missing-end-tag-name");
          ++pos_;
          state_ = State::kData;
        } else {
          Error("invalid-first-character-of-tag-name");
          comment_data_.clear();
          state_ = State::kBogusComment;  // reconsume
        }
        break;

      case State::kTagName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBeforeAttributeName;
        } else if (c == '/') {
          ++pos_;
          state_ = State::kSelfClosingStartTag;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitCurrentTag();
        } else if (IsAsciiUpper(c)) {
          AppendToTagName(ToAsciiLower(c));
          ++pos_;
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToTagName(0xFFFD);
          ++pos_;
        } else {
          AppendToTagName(c);
          ++pos_;
        }
        break;

      case State::kRCDATALessThanSign:
        if (c == '/') {
          ++pos_;
          temp_buffer_.clear();
          state_ = State::kRCDATAEndTagOpen;
        } else {
          EmitCharacterToken('<');
          state_ = State::kRCDATA;  // reconsume
        }
        break;

      case State::kRCDATAEndTagOpen:
        if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kEndTag;
          in_tag_ = true;
          state_ = State::kRCDATAEndTagName;  // reconsume
        } else {
          EmitCharacterToken('<');
          EmitCharacterToken('/');
          state_ = State::kRCDATA;  // reconsume
        }
        break;

      case State::kRCDATAEndTagName:
        HandleEndTagNameChar(c, State::kRCDATA);
        break;

      case State::kRAWTEXTLessThanSign:
        if (c == '/') {
          ++pos_;
          temp_buffer_.clear();
          state_ = State::kRAWTEXTEndTagOpen;
        } else {
          EmitCharacterToken('<');
          state_ = State::kRAWTEXT;  // reconsume
        }
        break;

      case State::kRAWTEXTEndTagOpen:
        if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kEndTag;
          in_tag_ = true;
          state_ = State::kRAWTEXTEndTagName;  // reconsume
        } else {
          EmitCharacterToken('<');
          EmitCharacterToken('/');
          state_ = State::kRAWTEXT;  // reconsume
        }
        break;

      case State::kRAWTEXTEndTagName:
        HandleEndTagNameChar(c, State::kRAWTEXT);
        break;

      case State::kScriptDataLessThanSign:
        if (c == '/') {
          ++pos_;
          temp_buffer_.clear();
          state_ = State::kScriptDataEndTagOpen;
        } else if (c == '!') {
          ++pos_;
          EmitCharacterToken('<');
          EmitCharacterToken('!');
          state_ = State::kScriptDataEscapeStart;
        } else {
          EmitCharacterToken('<');
          state_ = State::kScriptData;  // reconsume
        }
        break;

      case State::kScriptDataEndTagOpen:
        if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kEndTag;
          in_tag_ = true;
          state_ = State::kScriptDataEndTagName;  // reconsume
        } else {
          EmitCharacterToken('<');
          EmitCharacterToken('/');
          state_ = State::kScriptData;  // reconsume
        }
        break;

      case State::kScriptDataEndTagName:
        HandleEndTagNameChar(c, State::kScriptData);
        break;

      case State::kScriptDataEscapeStart:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataEscapeStartDash;
        } else {
          state_ = State::kScriptData;  // reconsume
        }
        break;

      case State::kScriptDataEscapeStartDash:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataEscapedDashDash;
        } else {
          state_ = State::kScriptData;  // reconsume
        }
        break;

      case State::kScriptDataEscaped:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataEscapedDash;
        } else if (c == '<') {
          ++pos_;
          state_ = State::kScriptDataEscapedLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kScriptDataEscapedDash:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataEscapedDashDash;
        } else if (c == '<') {
          ++pos_;
          state_ = State::kScriptDataEscapedLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
          state_ = State::kScriptDataEscaped;
        } else {
          EmitCharacterToken(c);
          ++pos_;
          state_ = State::kScriptDataEscaped;
        }
        break;

      case State::kScriptDataEscapedDashDash:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
        } else if (c == '<') {
          ++pos_;
          state_ = State::kScriptDataEscapedLessThanSign;
        } else if (c == '>') {
          ++pos_;
          EmitCharacterToken('>');
          state_ = State::kScriptData;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
          state_ = State::kScriptDataEscaped;
        } else {
          EmitCharacterToken(c);
          ++pos_;
          state_ = State::kScriptDataEscaped;
        }
        break;

      case State::kScriptDataEscapedLessThanSign:
        if (c == '/') {
          ++pos_;
          temp_buffer_.clear();
          state_ = State::kScriptDataEscapedEndTagOpen;
        } else if (IsAsciiAlpha(c)) {
          temp_buffer_.clear();
          EmitCharacterToken('<');
          state_ = State::kScriptDataDoubleEscapeStart;  // reconsume
        } else {
          EmitCharacterToken('<');
          state_ = State::kScriptDataEscaped;  // reconsume
        }
        break;

      case State::kScriptDataEscapedEndTagOpen:
        if (IsAsciiAlpha(c)) {
          current_tag_ = Token{};
          current_tag_.type = TokenType::kEndTag;
          in_tag_ = true;
          state_ = State::kScriptDataEscapedEndTagName;  // reconsume
        } else {
          EmitCharacterToken('<');
          EmitCharacterToken('/');
          state_ = State::kScriptDataEscaped;  // reconsume
        }
        break;

      case State::kScriptDataEscapedEndTagName:
        HandleEndTagNameChar(c, State::kScriptDataEscaped);
        break;

      case State::kScriptDataDoubleEscapeStart:
        if (IsAsciiWhitespace(c) || c == '/' || c == '>') {
          ++pos_;
          EmitCharacterToken(c);
          state_ = temp_buffer_ == "script" ? State::kScriptDataDoubleEscaped
                                            : State::kScriptDataEscaped;
        } else if (IsAsciiAlpha(c)) {
          ++pos_;
          temp_buffer_ += Utf8Encode(ToAsciiLower(c));
          EmitCharacterToken(c);
        } else {
          state_ = State::kScriptDataEscaped;  // reconsume
        }
        break;

      case State::kScriptDataDoubleEscaped:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataDoubleEscapedDash;
        } else if (c == '<') {
          ++pos_;
          EmitCharacterToken('<');
          state_ = State::kScriptDataDoubleEscapedLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
        } else {
          EmitCharacterToken(c);
          ++pos_;
        }
        break;

      case State::kScriptDataDoubleEscapedDash:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
          state_ = State::kScriptDataDoubleEscapedDashDash;
        } else if (c == '<') {
          ++pos_;
          EmitCharacterToken('<');
          state_ = State::kScriptDataDoubleEscapedLessThanSign;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
          state_ = State::kScriptDataDoubleEscaped;
        } else {
          EmitCharacterToken(c);
          ++pos_;
          state_ = State::kScriptDataDoubleEscaped;
        }
        break;

      case State::kScriptDataDoubleEscapedDashDash:
        if (c == '-') {
          ++pos_;
          EmitCharacterToken('-');
        } else if (c == '<') {
          ++pos_;
          EmitCharacterToken('<');
          state_ = State::kScriptDataDoubleEscapedLessThanSign;
        } else if (c == '>') {
          ++pos_;
          EmitCharacterToken('>');
          state_ = State::kScriptData;
        } else if (c == 0) {
          Error("unexpected-null-character");
          EmitCharacterToken(0xFFFD);
          ++pos_;
          state_ = State::kScriptDataDoubleEscaped;
        } else {
          EmitCharacterToken(c);
          ++pos_;
          state_ = State::kScriptDataDoubleEscaped;
        }
        break;

      case State::kScriptDataDoubleEscapedLessThanSign:
        if (c == '/') {
          ++pos_;
          temp_buffer_.clear();
          EmitCharacterToken('/');
          state_ = State::kScriptDataDoubleEscapeEnd;
        } else {
          state_ = State::kScriptDataDoubleEscaped;  // reconsume
        }
        break;

      case State::kScriptDataDoubleEscapeEnd:
        if (IsAsciiWhitespace(c) || c == '/' || c == '>') {
          ++pos_;
          EmitCharacterToken(c);
          state_ = temp_buffer_ == "script" ? State::kScriptDataEscaped
                                            : State::kScriptDataDoubleEscaped;
        } else if (IsAsciiAlpha(c)) {
          ++pos_;
          temp_buffer_ += Utf8Encode(ToAsciiLower(c));
          EmitCharacterToken(c);
        } else {
          state_ = State::kScriptDataDoubleEscaped;  // reconsume
        }
        break;

      case State::kBeforeAttributeName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (c == '/' || c == '>') {
          state_ = State::kAfterAttributeName;  // reconsume
        } else if (c == '=') {
          Error("unexpected-equals-sign-before-attribute-name");
          StartAttribute();
          AppendToAttributeName(c);
          ++pos_;
          state_ = State::kAttributeName;
        } else {
          StartAttribute();
          state_ = State::kAttributeName;  // reconsume
        }
        break;

      case State::kAttributeName:
        if (IsAsciiWhitespace(c) || c == '/' || c == '>') {
          state_ = State::kAfterAttributeName;  // reconsume
        } else if (c == '=') {
          ++pos_;
          state_ = State::kBeforeAttributeValue;
        } else if (IsAsciiUpper(c)) {
          AppendToAttributeName(ToAsciiLower(c));
          ++pos_;
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToAttributeName(0xFFFD);
          ++pos_;
        } else {
          if (c == '"' || c == '\'' || c == '<') Error("unexpected-character-in-attribute-name");
          AppendToAttributeName(c);
          ++pos_;
        }
        break;

      case State::kAfterAttributeName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (c == '/') {
          ++pos_;
          state_ = State::kSelfClosingStartTag;
        } else if (c == '=') {
          ++pos_;
          state_ = State::kBeforeAttributeValue;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitCurrentTag();
        } else {
          StartAttribute();
          state_ = State::kAttributeName;  // reconsume
        }
        break;

      case State::kBeforeAttributeValue:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (c == '"') {
          ++pos_;
          state_ = State::kAttributeValueDoubleQuoted;
        } else if (c == '\'') {
          ++pos_;
          state_ = State::kAttributeValueSingleQuoted;
        } else if (c == '>') {
          Error("missing-attribute-value");
          ++pos_;
          state_ = State::kData;
          EmitCurrentTag();
        } else {
          state_ = State::kAttributeValueUnquoted;  // reconsume
        }
        break;

      case State::kAttributeValueDoubleQuoted:
      case State::kAttributeValueSingleQuoted: {
        const char32_t quote = state_ == State::kAttributeValueDoubleQuoted ? '"' : '\'';
        if (c == quote) {
          ++pos_;
          FinishAttribute();
          state_ = State::kAfterAttributeValueQuoted;
        } else if (c == '&') {
          char_ref_start_ = pos_;
          return_state_ = state_;
          in_attribute_value_ = true;
          ++pos_;
          state_ = State::kNamedCharacterReference;
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToAttributeValue(0xFFFD);
          ++pos_;
        } else {
          AppendToAttributeValue(c);
          ++pos_;
        }
        break;
      }

      case State::kAttributeValueUnquoted:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          FinishAttribute();
          state_ = State::kBeforeAttributeName;
        } else if (c == '&') {
          char_ref_start_ = pos_;
          return_state_ = State::kAttributeValueUnquoted;
          in_attribute_value_ = true;
          ++pos_;
          state_ = State::kNamedCharacterReference;
        } else if (c == '>') {
          ++pos_;
          FinishAttribute();
          state_ = State::kData;
          EmitCurrentTag();
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToAttributeValue(0xFFFD);
          ++pos_;
        } else {
          if (c == '"' || c == '\'' || c == '<' || c == '=' || c == '`') {
            Error("unexpected-character-in-unquoted-attribute-value");
          }
          AppendToAttributeValue(c);
          ++pos_;
        }
        break;

      case State::kAfterAttributeValueQuoted:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBeforeAttributeName;
        } else if (c == '/') {
          ++pos_;
          state_ = State::kSelfClosingStartTag;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitCurrentTag();
        } else {
          Error("missing-whitespace-between-attributes");
          state_ = State::kBeforeAttributeName;  // reconsume
        }
        break;

      case State::kSelfClosingStartTag:
        if (c == '>') {
          ++pos_;
          current_tag_.self_closing = true;
          state_ = State::kData;
          EmitCurrentTag();
        } else {
          Error("unexpected-solidus-in-tag");
          state_ = State::kBeforeAttributeName;  // reconsume
        }
        break;

      case State::kBogusComment:
        if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitComment();
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToComment(0xFFFD);
          ++pos_;
        } else {
          AppendToComment(c);
          ++pos_;
        }
        break;

      case State::kMarkupDeclarationOpen:
        if (At(0) == '-' && At(1) == '-') {
          pos_ += 2;
          comment_data_.clear();
          state_ = State::kCommentStart;
        } else if (MatchAscii("doctype")) {
          pos_ += 7;
          state_ = State::kDoctype;
        } else if (At(0) == '[' && MatchAsciiAt(1, "CDATA[") &&
                   sink_.IsAdjustedCurrentNodeForeign()) {
          // "<![CDATA[" is only a CDATA section when the adjusted current node
          // is not an element in the HTML namespace.
          pos_ += 7;
          state_ = State::kCdataSection;
        } else {
          Error("incorrectly-opened-comment");
          comment_data_.clear();
          state_ = State::kBogusComment;  // reconsume
        }
        break;

      case State::kCdataSection:
        if (c == ']') {
          ++pos_;
          state_ = State::kCdataSectionBracket;
        } else {
          EmitCodePoint(c);
          ++pos_;
        }
        break;

      case State::kCdataSectionBracket:
        if (c == ']') {
          ++pos_;
          state_ = State::kCdataSectionEnd;
        } else {
          EmitCodePoint(']');
          state_ = State::kCdataSection;  // reconsume
        }
        break;

      case State::kCdataSectionEnd:
        if (c == '>') {
          ++pos_;
          state_ = State::kData;
        } else if (c == ']') {
          EmitCodePoint(']');
          ++pos_;
        } else {
          EmitCodePoint(']');
          EmitCodePoint(']');
          state_ = State::kCdataSection;  // reconsume
        }
        break;

      case State::kCommentStart:
        if (c == '-') {
          ++pos_;
          state_ = State::kCommentStartDash;
        } else if (c == '>') {
          Error("abrupt-closing-of-empty-comment");
          ++pos_;
          state_ = State::kData;
          EmitComment();
        } else {
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kCommentStartDash:
        if (c == '-') {
          ++pos_;
          state_ = State::kCommentEnd;
        } else if (c == '>') {
          Error("abrupt-closing-of-empty-comment");
          ++pos_;
          state_ = State::kData;
          EmitComment();
        } else {
          AppendToComment('-');
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kComment:
        if (c == '<') {
          ++pos_;
          AppendToComment('<');
          state_ = State::kCommentLessThanSign;
        } else if (c == '-') {
          ++pos_;
          state_ = State::kCommentEndDash;
        } else if (c == 0) {
          Error("unexpected-null-character");
          AppendToComment(0xFFFD);
          ++pos_;
        } else {
          AppendToComment(c);
          ++pos_;
        }
        break;

      case State::kCommentLessThanSign:
        if (c == '!') {
          ++pos_;
          AppendToComment('!');
          state_ = State::kCommentLessThanSignBang;
        } else if (c == '<') {
          ++pos_;
          AppendToComment('<');
        } else {
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kCommentLessThanSignBang:
        if (c == '-') {
          ++pos_;
          state_ = State::kCommentLessThanSignBangDash;
        } else {
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kCommentLessThanSignBangDash:
        if (c == '-') {
          ++pos_;
          state_ = State::kCommentLessThanSignBangDashDash;
        } else {
          state_ = State::kCommentEndDash;  // reconsume
        }
        break;

      case State::kCommentLessThanSignBangDashDash:
        if (c != '>') Error("nested-comment");
        state_ = State::kCommentEnd;  // reconsume
        break;

      case State::kCommentEndDash:
        if (c == '-') {
          ++pos_;
          state_ = State::kCommentEnd;
        } else {
          AppendToComment('-');
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kCommentEnd:
        if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitComment();
        } else if (c == '!') {
          ++pos_;
          state_ = State::kCommentEndBang;
        } else if (c == '-') {
          ++pos_;
          AppendToComment('-');
        } else {
          AppendToComment('-');
          AppendToComment('-');
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kCommentEndBang:
        if (c == '-') {
          ++pos_;
          AppendToComment('-');
          AppendToComment('-');
          AppendToComment('!');
          state_ = State::kCommentEndDash;
        } else if (c == '>') {
          Error("incorrectly-closed-comment");
          ++pos_;
          state_ = State::kData;
          EmitComment();
        } else {
          AppendToComment('-');
          AppendToComment('-');
          AppendToComment('!');
          state_ = State::kComment;  // reconsume
        }
        break;

      case State::kDoctype:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBeforeDoctypeName;
        } else if (c == '>') {
          state_ = State::kBeforeDoctypeName;  // reconsume
        } else {
          Error("missing-whitespace-before-doctype-name");
          state_ = State::kBeforeDoctypeName;  // reconsume
        }
        break;

      case State::kBeforeDoctypeName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (IsAsciiUpper(c)) {
          doctype_ = Token{};
          doctype_.type = TokenType::kDoctype;
          in_doctype_ = true;
          doctype_.name += Utf8Encode(ToAsciiLower(c));
          ++pos_;
          state_ = State::kDoctypeName;
        } else if (c == 0) {
          Error("unexpected-null-character");
          doctype_ = Token{};
          doctype_.type = TokenType::kDoctype;
          in_doctype_ = true;
          doctype_.name += Utf8Encode(0xFFFD);
          ++pos_;
          state_ = State::kDoctypeName;
        } else if (c == '>') {
          Error("missing-doctype-name");
          doctype_ = Token{};
          doctype_.type = TokenType::kDoctype;
          doctype_.force_quirks = true;
          in_doctype_ = true;
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          doctype_ = Token{};
          doctype_.type = TokenType::kDoctype;
          in_doctype_ = true;
          doctype_.name += Utf8Encode(c);
          ++pos_;
          state_ = State::kDoctypeName;
        }
        break;

      case State::kDoctypeName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kAfterDoctypeName;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else if (IsAsciiUpper(c)) {
          doctype_.name += Utf8Encode(ToAsciiLower(c));
          ++pos_;
        } else if (c == 0) {
          Error("unexpected-null-character");
          doctype_.name += Utf8Encode(0xFFFD);
          ++pos_;
        } else {
          doctype_.name += Utf8Encode(c);
          ++pos_;
        }
        break;

      case State::kAfterDoctypeName:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else if (MatchAscii("public")) {
          pos_ += 6;
          state_ = State::kAfterDoctypePublicKeyword;
        } else if (MatchAscii("system")) {
          pos_ += 6;
          state_ = State::kAfterDoctypeSystemKeyword;
        } else {
          Error("invalid-character-sequence-after-doctype-name");
          doctype_.force_quirks = true;
          state_ = State::kBogusDoctype;  // reconsume
        }
        break;

      case State::kAfterDoctypePublicKeyword:
      case State::kBeforeDoctypePublicIdentifier:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBeforeDoctypePublicIdentifier;
        } else if (c == '"' || c == '\'') {
          if (state_ == State::kAfterDoctypePublicKeyword) {
            Error("missing-whitespace-before-doctype-public-identifier");
          }
          ++pos_;
          doctype_.public_id.clear();
          state_ = c == '"' ? State::kDoctypePublicIdentifierDoubleQuoted
                            : State::kDoctypePublicIdentifierSingleQuoted;
        } else if (c == '>') {
          Error(state_ == State::kAfterDoctypePublicKeyword
                    ? "missing-doctype-public-identifier"
                    : "missing-doctype-public-identifier");
          doctype_.force_quirks = true;
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          Error(state_ == State::kAfterDoctypePublicKeyword
                    ? "missing-quote-before-doctype-public-identifier"
                    : "missing-quote-before-doctype-public-identifier");
          doctype_.force_quirks = true;
          state_ = State::kBogusDoctype;  // reconsume
        }
        break;

      case State::kDoctypePublicIdentifierDoubleQuoted:
      case State::kDoctypePublicIdentifierSingleQuoted: {
        const char32_t quote =
            state_ == State::kDoctypePublicIdentifierDoubleQuoted ? '"' : '\'';
        if (c == quote) {
          ++pos_;
          state_ = State::kAfterDoctypePublicIdentifier;
        } else if (c == 0) {
          Error("unexpected-null-character");
          doctype_.public_id += Utf8Encode(0xFFFD);
          ++pos_;
        } else if (c == '>') {
          Error("abrupt-doctype-public-identifier");
          doctype_.force_quirks = true;
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          doctype_.public_id += Utf8Encode(c);
          ++pos_;
        }
        break;
      }

      case State::kAfterDoctypePublicIdentifier:
      case State::kBetweenDoctypePublicAndSystemIdentifiers:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBetweenDoctypePublicAndSystemIdentifiers;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else if (c == '"' || c == '\'') {
          if (state_ == State::kAfterDoctypePublicIdentifier) {
            Error("missing-whitespace-between-doctype-public-and-system-identifiers");
          }
          ++pos_;
          doctype_.system_id.clear();
          state_ = c == '"' ? State::kDoctypeSystemIdentifierDoubleQuoted
                            : State::kDoctypeSystemIdentifierSingleQuoted;
        } else {
          Error(state_ == State::kAfterDoctypePublicIdentifier
                    ? "missing-quote-before-doctype-system-identifier"
                    : "missing-quote-before-doctype-system-identifier");
          doctype_.force_quirks = true;
          state_ = State::kBogusDoctype;  // reconsume
        }
        break;

      case State::kAfterDoctypeSystemKeyword:
      case State::kBeforeDoctypeSystemIdentifier:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
          state_ = State::kBeforeDoctypeSystemIdentifier;
        } else if (c == '"' || c == '\'') {
          if (state_ == State::kAfterDoctypeSystemKeyword) {
            Error("missing-whitespace-before-doctype-system-identifier");
          }
          ++pos_;
          doctype_.system_id.clear();
          state_ = c == '"' ? State::kDoctypeSystemIdentifierDoubleQuoted
                            : State::kDoctypeSystemIdentifierSingleQuoted;
        } else if (c == '>') {
          Error("missing-doctype-system-identifier");
          doctype_.force_quirks = true;
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          Error(state_ == State::kAfterDoctypeSystemKeyword
                    ? "missing-quote-before-doctype-system-identifier"
                    : "missing-quote-before-doctype-system-identifier");
          doctype_.force_quirks = true;
          state_ = State::kBogusDoctype;  // reconsume
        }
        break;

      case State::kDoctypeSystemIdentifierDoubleQuoted:
      case State::kDoctypeSystemIdentifierSingleQuoted: {
        const char32_t quote =
            state_ == State::kDoctypeSystemIdentifierDoubleQuoted ? '"' : '\'';
        if (c == quote) {
          ++pos_;
          state_ = State::kAfterDoctypeSystemIdentifier;
        } else if (c == 0) {
          Error("unexpected-null-character");
          doctype_.system_id += Utf8Encode(0xFFFD);
          ++pos_;
        } else if (c == '>') {
          Error("abrupt-doctype-system-identifier");
          doctype_.force_quirks = true;
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          doctype_.system_id += Utf8Encode(c);
          ++pos_;
        }
        break;
      }

      case State::kAfterDoctypeSystemIdentifier:
        if (IsAsciiWhitespace(c)) {
          ++pos_;
        } else if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else {
          Error("unexpected-character-after-doctype-system-identifier");
          state_ = State::kBogusDoctype;  // reconsume
        }
        break;

      case State::kBogusDoctype:
        if (c == '>') {
          ++pos_;
          state_ = State::kData;
          EmitDoctype();
        } else if (c == 0) {
          Error("unexpected-null-character");
          ++pos_;
        } else {
          ++pos_;
        }
        break;

      case State::kNamedCharacterReference: {
        // Entity names are ASCII; build the longest ASCII run once and probe
        // it from the longest candidate down to the shortest (longest match wins).
        std::string ascii;
        const std::size_t limit = std::min<std::size_t>(input_.size() - pos_, kMaxEntityNameLength);
        while (ascii.size() < limit && input_[pos_ + ascii.size()] < 0x80) {
          ascii.push_back(static_cast<char>(input_[pos_ + ascii.size()]));
        }
        const EntityEntry* match = nullptr;
        std::size_t match_length = 0;
        for (std::size_t length = ascii.size(); length >= 2; --length) {
          if ((match = FindEntity(std::string_view(ascii).substr(0, length))) != nullptr) {
            match_length = length;
            break;
          }
        }
        if (match != nullptr) {
          const bool ends_with_semicolon = ascii[match_length - 1] == ';';
          const char32_t next = At(match_length);
          if (!ends_with_semicolon && in_attribute_value_ && ascii[match_length - 1] != '=' &&
              (next == '=' || IsAsciiAlnum(next))) {
            // Historical rule: inside attributes, "&ampx" style references stay literal.
            FlushRange(char_ref_start_, pos_ + match_length);
          } else {
            if (!ends_with_semicolon) Error("missing-semicolon-after-character-reference");
            EmitCodePoint(match->first);
            if (match->count == 2) EmitCodePoint(match->second);
          }
          pos_ += match_length;
          state_ = return_state_;
          in_attribute_value_ = false;
        } else {
          // Not a named reference: "&" has not been emitted yet because the
          // next character may still start a numeric character reference.
          ampersand_pending_ = true;
          state_ = State::kAmbiguousAmpersand;
        }
        break;
      }

      case State::kAmbiguousAmpersand:
        if (c == '#') {
          character_reference_code_ = 0;
          ++pos_;
          state_ = State::kNumericCharacterReferenceStart;
        } else {
          if (ampersand_pending_) {
            ampersand_pending_ = false;
            FlushRange(char_ref_start_, pos_);
          }
          if (IsAsciiAlnum(c)) {
            EmitCodePoint(c);
            ++pos_;
          } else if (c == ';') {
            Error("unknown-named-character-reference");
            state_ = return_state_;
            in_attribute_value_ = false;  // reconsume
          } else {
            state_ = return_state_;
            in_attribute_value_ = false;  // reconsume
          }
        }
        break;

      case State::kNumericCharacterReferenceStart:
        character_reference_code_ = 0;
        if (c == 'x' || c == 'X') {
          ++pos_;
          state_ = State::kHexadecimalCharacterReferenceStart;
        } else {
          state_ = State::kDecimalCharacterReferenceStart;  // reconsume
        }
        break;

      case State::kHexadecimalCharacterReferenceStart:
        if (IsAsciiHexDigit(c)) {
          state_ = State::kHexadecimalCharacterReference;  // reconsume
        } else {
          Error("absence-of-digits-in-numeric-character-reference");
          FlushRange(char_ref_start_, pos_);
          state_ = return_state_;
          in_attribute_value_ = false;
        }
        break;

      case State::kDecimalCharacterReferenceStart:
        if (IsAsciiDigit(c)) {
          state_ = State::kDecimalCharacterReference;  // reconsume
        } else {
          Error("absence-of-digits-in-numeric-character-reference");
          FlushRange(char_ref_start_, pos_);
          state_ = return_state_;
          in_attribute_value_ = false;
        }
        break;

      case State::kHexadecimalCharacterReference:
        if (IsAsciiHexDigit(c)) {
          if (character_reference_code_ < 0x110000) {
            character_reference_code_ = character_reference_code_ * 16 + HexValue(c);
          }
          ++pos_;
        } else if (c == ';') {
          ++pos_;
          state_ = State::kNumericCharacterReferenceEnd;
        } else {
          Error("missing-semicolon-after-character-reference");
          state_ = State::kNumericCharacterReferenceEnd;  // reconsume
        }
        break;

      case State::kDecimalCharacterReference:
        if (IsAsciiDigit(c)) {
          if (character_reference_code_ < 0x110000) {
            character_reference_code_ = character_reference_code_ * 10 + (c - '0');
          }
          ++pos_;
        } else if (c == ';') {
          ++pos_;
          state_ = State::kNumericCharacterReferenceEnd;
        } else {
          Error("missing-semicolon-after-character-reference");
          state_ = State::kNumericCharacterReferenceEnd;  // reconsume
        }
        break;

      case State::kNumericCharacterReferenceEnd:
        EmitCodePoint(ResolveNumericReferenceCode());
        state_ = return_state_;
        in_attribute_value_ = false;
        break;
    }
  }
}

void Tokenizer::HandleEof() {
  for (;;) {
    switch (state_) {
      // States that simply end the input.
      case State::kData:
      case State::kRCDATA:
      case State::kRAWTEXT:
      case State::kScriptData:
      case State::kPlaintext:
      case State::kScriptDataEscapeStart:
      case State::kScriptDataEscapeStartDash:
      case State::kScriptDataDoubleEscapeStart:
      case State::kScriptDataDoubleEscapedLessThanSign:
      case State::kScriptDataDoubleEscapeEnd: {
        Token token;
        token.type = TokenType::kEndOfFile;
        sink_.Emit(std::move(token));
        return;
      }
      case State::kScriptDataEscaped:
      case State::kScriptDataEscapedDash:
      case State::kScriptDataEscapedDashDash:
      case State::kScriptDataDoubleEscaped:
      case State::kScriptDataDoubleEscapedDash:
      case State::kScriptDataDoubleEscapedDashDash:
        Error("eof-in-script-html-comment-like-text");
        break;

      case State::kCdataSection:
      case State::kCdataSectionBracket:
      case State::kCdataSectionEnd:
        Error("eof-in-cdata");
        break;

      case State::kTagOpen:
        Error("eof-before-tag-name");
        EmitCharacterToken('<');
        break;
      case State::kEndTagOpen:
        Error("eof-before-tag-name");
        EmitCharacterToken('<');
        EmitCharacterToken('/');
        break;

      case State::kTagName:
      case State::kBeforeAttributeName:
      case State::kAttributeName:
      case State::kAfterAttributeName:
      case State::kBeforeAttributeValue:
      case State::kAttributeValueDoubleQuoted:
      case State::kAttributeValueSingleQuoted:
      case State::kAttributeValueUnquoted:
      case State::kAfterAttributeValueQuoted:
      case State::kSelfClosingStartTag:
        Error("eof-in-tag");
        in_tag_ = false;
        current_tag_ = Token{};
        break;

      case State::kRCDATALessThanSign:
      case State::kRAWTEXTLessThanSign:
      case State::kScriptDataLessThanSign:
      case State::kScriptDataEscapedLessThanSign:
        EmitCharacterToken('<');
        break;
      case State::kRCDATAEndTagOpen:
      case State::kRAWTEXTEndTagOpen:
      case State::kScriptDataEndTagOpen:
      case State::kScriptDataEscapedEndTagOpen:
        EmitCharacterToken('<');
        EmitCharacterToken('/');
        break;
      case State::kRCDATAEndTagName:
      case State::kRAWTEXTEndTagName:
      case State::kScriptDataEndTagName:
      case State::kScriptDataEscapedEndTagName:
        EmitCharacterToken('<');
        EmitCharacterToken('/');
        for (char buffered : temp_buffer_) EmitCharacterToken(static_cast<unsigned char>(buffered));
        temp_buffer_.clear();
        break;

      case State::kBogusComment:
      case State::kCommentStart:
      case State::kCommentStartDash:
      case State::kComment:
      case State::kCommentLessThanSign:
      case State::kCommentLessThanSignBang:
      case State::kCommentLessThanSignBangDash:
      case State::kCommentLessThanSignBangDashDash:
      case State::kCommentEndDash:
      case State::kCommentEnd:
      case State::kCommentEndBang: {
        if (state_ != State::kBogusComment) Error("eof-in-comment");
        EmitComment();
        break;
      }
      case State::kMarkupDeclarationOpen:
        Error("incorrectly-opened-comment");
        comment_data_.clear();
        state_ = State::kBogusComment;
        continue;

      case State::kDoctype:
      case State::kBeforeDoctypeName:
      case State::kDoctypeName:
      case State::kAfterDoctypeName:
      case State::kAfterDoctypePublicKeyword:
      case State::kBeforeDoctypePublicIdentifier:
      case State::kDoctypePublicIdentifierDoubleQuoted:
      case State::kDoctypePublicIdentifierSingleQuoted:
      case State::kAfterDoctypePublicIdentifier:
      case State::kBetweenDoctypePublicAndSystemIdentifiers:
      case State::kAfterDoctypeSystemKeyword:
      case State::kBeforeDoctypeSystemIdentifier:
      case State::kDoctypeSystemIdentifierDoubleQuoted:
      case State::kDoctypeSystemIdentifierSingleQuoted:
      case State::kAfterDoctypeSystemIdentifier:
        Error("eof-in-doctype");
        if (!in_doctype_) {
          doctype_ = Token{};
          doctype_.type = TokenType::kDoctype;
        }
        doctype_.force_quirks = true;
        EmitDoctype();
        break;
      case State::kBogusDoctype:
        EmitDoctype();
        break;


      case State::kNamedCharacterReference:
        ampersand_pending_ = true;
        state_ = State::kAmbiguousAmpersand;
        continue;
      case State::kAmbiguousAmpersand:
        if (ampersand_pending_) {
          ampersand_pending_ = false;
          FlushRange(char_ref_start_, pos_);
        }
        state_ = return_state_;
        in_attribute_value_ = false;
        continue;
      case State::kNumericCharacterReferenceStart:
        state_ = State::kDecimalCharacterReferenceStart;
        continue;
      case State::kHexadecimalCharacterReferenceStart:
      case State::kDecimalCharacterReferenceStart:
        Error("absence-of-digits-in-numeric-character-reference");
        FlushRange(char_ref_start_, pos_);
        state_ = return_state_;
        in_attribute_value_ = false;
        continue;
      case State::kHexadecimalCharacterReference:
      case State::kDecimalCharacterReference:
        Error("missing-semicolon-after-character-reference");
        state_ = State::kNumericCharacterReferenceEnd;
        continue;
      case State::kNumericCharacterReferenceEnd:
        EmitCodePoint(ResolveNumericReferenceCode());
        state_ = return_state_;
        in_attribute_value_ = false;
        continue;
    }
    Token token;
    token.type = TokenType::kEndOfFile;
    sink_.Emit(std::move(token));
    return;
  }
}

}  // namespace ultra::engine::html
