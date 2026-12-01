// URL مطلق — تحليل صارم (لا base resolution، لا IDNA). المرجع الوحيد للتطبيع داخل Ultra net.
#include "ultra/net/net.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <arpa/inet.h>

namespace ultra::net {

static bool IEquals(const std::string& a, const char* b) {
  return a.size() == std::strlen(b) && strncasecmp(a.c_str(), b, a.size()) == 0;
}

const char* HttpMethodName(HttpMethod m) {
  switch (m) {
    case HttpMethod::kGet:
      return "GET";
    case HttpMethod::kHead:
      return "HEAD";
    case HttpMethod::kPost:
      return "POST";
    case HttpMethod::kPut:
      return "PUT";
    case HttpMethod::kPatch:
      return "PATCH";
    case HttpMethod::kDelete:
      return "DELETE";
    case HttpMethod::kOptions:
      return "OPTIONS";
  }
  return "INVALID";
}

bool ParseHttpMethod(const std::string& s, HttpMethod* out) {
  if (!out) return false;
  if (IEquals(s, "GET"))
    *out = HttpMethod::kGet;
  else if (IEquals(s, "HEAD"))
    *out = HttpMethod::kHead;
  else if (IEquals(s, "POST"))
    *out = HttpMethod::kPost;
  else if (IEquals(s, "PUT"))
    *out = HttpMethod::kPut;
  else if (IEquals(s, "PATCH"))
    *out = HttpMethod::kPatch;
  else if (IEquals(s, "DELETE"))
    *out = HttpMethod::kDelete;
  else if (IEquals(s, "OPTIONS"))
    *out = HttpMethod::kOptions;
  else
    return false;
  return true;
}

static int SchemeDefaultPort(const std::string& scheme_lc) {
  if (scheme_lc == "http" || scheme_lc == "ws") return 80;
  if (scheme_lc == "https" || scheme_lc == "wss") return 443;
  return -1;
}

bool ParseUrl(const std::string& input, Url* out, std::string* error) {
  if (error) error->clear();
  auto fail = [&](const char* msg) {
    if (error) *error = msg;
    return false;
  };
  if (!out) return fail("null output");
  *out = Url{};
  for (unsigned char c : input)
    if (c < 0x21 || c == 0x7f || c == '\\') return fail("control/space/backslash in URL");
  Url u;
  u.raw = input;
  if (input.empty() || input.size() > 8192) return fail("empty or too long url");

  const size_t colon = input.find(':');
  if (colon == std::string::npos || colon == 0) return fail("missing scheme");
  const std::string scheme = input.substr(0, colon);
  if (!isalpha(static_cast<unsigned char>(scheme[0])))
    return fail("scheme must start with a letter");
  for (char c : scheme) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (!(isalnum(uc) || c == '+' || c == '.' || c == '-')) return fail("bad scheme character");
  }
  std::string scheme_lc = scheme;
  for (auto& c : scheme_lc) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  const int def_port = SchemeDefaultPort(scheme_lc);
  if (def_port < 0) return fail("scheme not supported");
  u.scheme = scheme_lc;

  std::string rest = input.substr(colon + 1);
  if (rest.compare(0, 2, "//") != 0) return fail("scheme requires //authority");
  rest.erase(0, 2);

  // fragment يُجرّد — لا يصل للشبكة أبدًا
  const size_t frag = rest.find('#');
  if (frag != std::string::npos) {
    u.fragment = rest.substr(frag + 1);
    rest.erase(frag);
  }
  // نهاية الـ authority = أول '/' أو '?' أو نهاية السلسلة
  const size_t aend = rest.find_first_of("/?");
  const std::string authority = (aend == std::string::npos) ? rest : rest.substr(0, aend);
  std::string path_query;
  if (aend == std::string::npos) {
    path_query = "/";
  } else if (rest[aend] == '/') {
    path_query = rest.substr(aend);
  } else {  // '?' — المسار كان فارغًا
    path_query = "/" + rest.substr(aend);
  }

  // userinfo@host[:port]
  std::string hostport = authority;
  const size_t at = hostport.rfind('@');
  if (at != std::string::npos) {
    u.userinfo = hostport.substr(0, at);
    hostport.erase(0, at + 1);
    if (u.userinfo.find('@') != std::string::npos) return fail("bad userinfo");
  }
  if (hostport.empty()) return fail("empty host");

  auto parse_port = [&](const std::string& ps, uint16_t* port_out) -> bool {
    if (ps.empty() || ps.find_first_not_of("0123456789") != std::string::npos) return false;
    const long p = std::strtol(ps.c_str(), nullptr, 10);
    if (p <= 0 || p > 65535) return false;
    *port_out = static_cast<uint16_t>(p);
    return true;
  };

  if (hostport.front() == '[') {  // IPv6 literal
    const size_t rb = hostport.find(']');
    if (rb == std::string::npos) return fail("unterminated IPv6 literal");
    u.host = hostport.substr(1, rb - 1);
    in6_addr addr{};
    char canonical[INET6_ADDRSTRLEN]{};
    if (inet_pton(AF_INET6, u.host.c_str(), &addr) != 1) return fail("invalid IPv6 literal");
    inet_ntop(AF_INET6, &addr, canonical, sizeof canonical);
    u.host = canonical;
    const std::string after = hostport.substr(rb + 1);
    if (after.empty()) {
      u.port = static_cast<uint16_t>(def_port);
    } else if (after.front() == ':') {
      if (!parse_port(after.substr(1), &u.port)) return fail("bad port");
    } else {
      return fail("garbage after IPv6 literal");
    }
  } else {
    const size_t ci = hostport.rfind(':');
    if (ci != std::string::npos) {
      if (!parse_port(hostport.substr(ci + 1), &u.port)) return fail("bad port");
      u.host = hostport.substr(0, ci);
    } else {
      u.host = hostport;
      u.port = static_cast<uint16_t>(def_port);
    }
  }
  if (u.host.empty()) return fail("empty host");
  if (hostport.front() != '[') {
    if (u.host.size() > 253) return fail("host too long");
    for (unsigned char c : u.host)
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.'))
        return fail("non-ASCII/invalid DNS host");
    size_t pos = 0;
    while (pos < u.host.size()) {
      auto end = u.host.find('.', pos);
      auto label = u.host.substr(pos, end == std::string::npos ? end : end - pos);
      if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-')
        return fail("invalid host label");
      if (end == std::string::npos) break;
      pos = end + 1;
    }
    // Reject ambiguous IPv4 forms accepted by libc (octal, integer, shortened).
    const auto last = u.host.substr(
        u.host.find_last_of('.') == std::string::npos ? 0 : u.host.find_last_of('.') + 1);
    const bool numeric =
        !last.empty() && (last.find_first_not_of("0123456789") == std::string::npos ||
                          last.rfind("0x", 0) == 0 || last.rfind("0X", 0) == 0);
    if (numeric) {
      in_addr addr{};
      char canonical[INET_ADDRSTRLEN]{};
      if (inet_pton(AF_INET, u.host.c_str(), &addr) != 1) return fail("ambiguous/invalid IPv4");
      inet_ntop(AF_INET, &addr, canonical, sizeof canonical);
      if (u.host != canonical) return fail("noncanonical IPv4");
    }
  }

  // المسار/الاستعلام: امنع CR/LF وكل التحكم < 0x21 وDEL — حقن الترويسات يبدأ هنا
  for (char c : path_query) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc < 0x21 || uc == 0x7F) return fail("bad character in path/query (control byte)");
  }
  for (char c : u.host) {  // IDNA خارج النطاق — موثّق
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc < 0x21 || uc == 0x7F || c == '/' || c == '?' || c == '#' || c == '@' || c == '[' ||
        c == ']')
      return fail("bad host character");
  }
  for (auto& c : u.host) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  u.path = path_query;
  *out = std::move(u);
  return true;
}

}  // namespace ultra::net
