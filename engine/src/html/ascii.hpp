// Internal ASCII helpers shared by the HTML engine sources (not a public header).
#pragma once

#include <cstdint>

namespace ultra::engine::html {

constexpr char32_t kEof = 0xFFFFFFFFu;

inline bool IsAsciiWhitespace(char32_t c) {
  return c == 0x09 || c == 0x0A || c == 0x0C || c == 0x0D || c == 0x20;
}
inline bool IsAsciiWhitespaceByte(char c) {
  return c == '\t' || c == '\n' || c == '\f' || c == '\r' || c == ' ';
}
inline bool IsAsciiAlpha(char32_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
inline bool IsAsciiDigit(char32_t c) { return c >= '0' && c <= '9'; }
inline bool IsAsciiAlnum(char32_t c) { return IsAsciiAlpha(c) || IsAsciiDigit(c); }
inline bool IsAsciiHexDigit(char32_t c) {
  return IsAsciiDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
inline bool IsAsciiUpper(char32_t c) { return c >= 'A' && c <= 'Z'; }
inline char32_t ToAsciiLower(char32_t c) { return IsAsciiUpper(c) ? c + 0x20 : c; }

}  // namespace ultra::engine::html
