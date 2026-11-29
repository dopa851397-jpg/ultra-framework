// Base64 (RFC 4648) ترميز فقط — للاستخدامات البروتوكولية (userinfo، مفتاح WS). ليس تشفيرًا.
#pragma once
#include <string>
namespace ultra::net {
inline std::string Base64Encode(const std::string& in) {
  static const char* kAlph = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((in.size() + 2) / 3) * 4);
  for (size_t i = 0; i < in.size(); i += 3) {
    const uint32_t b0 = static_cast<unsigned char>(in[i]);
    const uint32_t b1 = (i + 1 < in.size()) ? static_cast<unsigned char>(in[i + 1]) : 0;
    const uint32_t b2 = (i + 2 < in.size()) ? static_cast<unsigned char>(in[i + 2]) : 0;
    const uint32_t n = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlph[(n >> 18) & 63]);
    out.push_back(kAlph[(n >> 12) & 63]);
    out.push_back((i + 1 < in.size()) ? kAlph[(n >> 6) & 63] : '=');
    out.push_back((i + 2 < in.size()) ? kAlph[n & 63] : '=');
  }
  return out;
}
}  // namespace ultra::net
