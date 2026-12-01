// ultra::webrt — أدوات HTTP/Cookie/CORS/Storage المشتركة (تُدرج في webrt.cpp مرة واحدة).
// مفصولة لأجل القراءة والتدقيق؛ تُبنى ضمن libwebrt_ultra (انظر ultra.ub.json).
#include "webrt_net_helpers.hpp"
#include "ultra/net/cors.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>
#include <charconv>
#include "ultra/time.hpp"

namespace ultra::webrt {

struct FetchHeader {
  std::string name;
  std::string value;
};

static bool IEqualsCi(const std::string& a, const char* b) {
  if (a.size() != std::strlen(b)) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
  return true;
}
static std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  return (a == std::string::npos) ? std::string() : s.substr(a, b - a + 1);
}
static std::string Lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
// آخر قيمة للترويسة (find case-insensitive)؛ فارغة إن غابت
std::string HeaderGet(const std::vector<std::pair<std::string, std::string>>& headers,
                      const std::string& name_ci) {
  std::string out;
  const std::string want = Lower(name_ci);
  for (const auto& h : headers)
    if (Lower(h.first) == want) out = Trim(h.second);
  return out;
}
std::vector<std::string> HeaderGetAll(
    const std::vector<std::pair<std::string, std::string>>& headers, const std::string& name_ci) {
  std::vector<std::string> out;
  const std::string want = Lower(name_ci);
  for (const auto& h : headers)
    if (Lower(h.first) == want) out.push_back(Trim(h.second));
  return out;
}

// ---------------- Cookie jar ----------------
static std::string PathOf(const std::string& url) {
  ultra::net::Url u;
  std::string err;
  if (!ultra::net::ParseUrl(url, &u, &err)) return "/";
  std::string p = u.path.empty() ? "/" : u.path;
  const size_t q = p.find('?');
  if (q != std::string::npos) p = p.substr(0, q);
  if (p.empty()) p = "/";
  return p;
}
static std::string HostOf(const std::string& url) {
  ultra::net::Url u;
  std::string err;
  if (!ultra::net::ParseUrl(url, &u, &err)) return {};
  return Lower(u.host);
}
static bool IsHttps(const std::string& url) {
  ultra::net::Url u;
  std::string err;
  return ultra::net::ParseUrl(url, &u, &err) && u.scheme == "https";
}
// مسار الكوكي: الدليل حتى آخر '/'، أو "/" إذا لم يوجد
static std::string DefaultCookiePath(const std::string& req_path) {
  const size_t slash = req_path.find_last_of('/');
  if (slash == 0 || slash == std::string::npos) return "/";
  return req_path.substr(0, slash);
}
static bool CookiePathMatches(const std::string& cookie_path, const std::string& req_path) {
  if (req_path.size() < cookie_path.size()) return false;
  if (req_path.compare(0, cookie_path.size(), cookie_path) != 0) return false;
  if (cookie_path.size() < req_path.size() && !cookie_path.empty() && cookie_path.back() != '/') {
    // المطابقة على حدود القطعة: /a يطابق /a/b لا /abc
    if (req_path[cookie_path.size()] != '/') return false;
  }
  return true;
}

void StoreCookies(std::vector<WebrtCookie>& jar, const std::string& url,
                  const std::vector<std::string>& set_cookie_lines) {
  const std::string host = HostOf(url);
  if (host.empty()) return;
  const std::string req_path = PathOf(url);
  jar.erase(std::remove_if(jar.begin(), jar.end(),
                           [](const WebrtCookie& c) {
                             return c.expires_ms && c.expires_ms <= ultra::MonotonicMs();
                           }),
            jar.end());
  for (const std::string& line : set_cookie_lines) {
    if (line.size() > 4096) continue;
    // name=value [; Attr=...]*
    std::string name, value;
    size_t semi = line.find(';');
    std::string nv = Trim(semi == std::string::npos ? line : line.substr(0, semi));
    size_t eq = nv.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    name = Trim(nv.substr(0, eq));
    value = Trim(nv.substr(eq + 1));
    if (name.empty() || !ultra::net::ValidHeader(name, "")) continue;
    bool invalid = false;
    for (unsigned char c : value)
      if (c < 0x21 || c > 0x7e || c == '"' || c == ',' || c == ';' || c == '\\') invalid = true;
    if (invalid) continue;
    WebrtCookie ck;
    ck.name = name;
    ck.value = value;
    ck.host = host;
    ck.path = DefaultCookiePath(req_path);
    bool max_age_seen = false;
    long max_age = -1;
    size_t pos = semi == std::string::npos ? std::string::npos : semi + 1;
    while (pos != std::string::npos && pos < line.size()) {
      size_t next = line.find(';', pos);
      std::string attr =
          Trim(line.substr(pos, next == std::string::npos ? std::string::npos : next - pos));
      pos = (next == std::string::npos) ? next : next + 1;
      if (attr.empty()) continue;
      size_t aeq = attr.find('=');
      std::string an = Lower(Trim(aeq == std::string::npos ? attr : attr.substr(0, aeq)));
      std::string av = (aeq == std::string::npos) ? std::string() : Trim(attr.substr(aeq + 1));
      if (an == "path" && !av.empty())
        ck.path = av;
      else if (an == "secure")
        ck.secure = true;
      else if (an == "httponly")
        ck.http_only = true;
      else if (an == "max-age") {
        auto parsed = std::from_chars(av.data(), av.data() + av.size(), max_age);
        max_age_seen = parsed.ec == std::errc() && parsed.ptr == av.data() + av.size();
      }
    }
    // حذف: قيمة فارغة أو Max-Age <= 0
    if (value.empty() || (max_age_seen && max_age <= 0)) {
      jar.erase(std::remove_if(jar.begin(), jar.end(),
                               [&](const WebrtCookie& c) {
                                 return c.host == host && c.name == name && c.path == ck.path;
                               }),
                jar.end());
      continue;
    }
    if (ck.secure && !IsHttps(url))
      continue;  // do not accept Secure cookies from plaintext origins
    if (max_age_seen && max_age > 0)
      ck.expires_ms =
          ultra::MonotonicMs() + static_cast<uint64_t>(std::min<long>(max_age, 34560000)) * 1000;
    // استبدال بنفس host+name+path
    bool replaced = false;
    for (auto& c : jar) {
      if (c.host == host && c.name == name && c.path == ck.path) {
        c = ck;
        replaced = true;
        break;
      }
    }
    if (!replaced) {
      if (jar.size() >= 256) jar.erase(jar.begin());
      jar.push_back(std::move(ck));
    }
  }
}

std::string BuildCookieHeader(const std::vector<WebrtCookie>& jar, const std::string& url) {
  const std::string host = HostOf(url);
  if (host.empty()) return {};
  const std::string req_path = PathOf(url);
  const bool https = IsHttps(url);
  std::string out;
  for (const auto& c : jar) {
    if (c.expires_ms && c.expires_ms <= ultra::MonotonicMs()) continue;
    if (out.size() + c.name.size() + c.value.size() + 3 > 8192) continue;
    if (c.host != host || !CookiePathMatches(c.path, req_path)) continue;
    if (c.secure && !https) continue;
    if (!out.empty()) out += "; ";
    out += c.name + "=" + c.value;
  }
  return out;
}

// Shared, tested native CORS implementation; no second permissive parser here.
bool CorsIsSimpleRequest(ultra::net::HttpMethod m,
                         const std::vector<std::pair<std::string, std::string>>& h) {
  return ultra::net::CorsSimpleRequest(m, h);
}
std::string CorsNonSimpleHeadersCsv(const std::vector<std::pair<std::string, std::string>>& h) {
  return ultra::net::CorsUnsafeHeaders(h);
}
bool CorsOriginAllowed(const std::string& origin, const std::string& acao, bool credentials) {
  return ultra::net::CorsAllowOrigin(origin, acao, credentials);
}
CorsPreflightResult CorsCheckPreflight(const std::string& origin, ultra::net::HttpMethod m,
                                       const std::string& headers,
                                       const ultra::net::HttpResponse& r, bool credentials) {
  std::string reason;
  bool ok = ultra::net::CorsPreflightAllowed(origin, m, headers, r, credentials, &reason);
  return {ok, reason};
}
std::vector<std::pair<std::string, std::string>> FilterResponseHeadersForJs(
    const std::vector<std::pair<std::string, std::string>>& h, bool credentials) {
  return ultra::net::CorsVisibleHeaders(h, credentials);
}

// ---------------- localStorage persistence (flat JSON string map) ----------------
static void JsonEscapeAppend(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else
          out += (char)c;
    }
  }
  out += '"';
}
std::string LsSerialize(const std::vector<std::pair<std::string, std::string>>& items) {
  std::string out = "{";
  bool first = true;
  for (const auto& kv : items) {
    if (!first) out += ',';
    first = false;
    JsonEscapeAppend(out, kv.first);
    out += ':';
    JsonEscapeAppend(out, kv.second);
  }
  out += '}';
  return out;
}
// محلل flat-JSON صارم؛ false + out={} عند أي خلل (الملف .corrupt يُعاد تسميته من المستدعي)
static bool ValidUtf8(const std::string& text) {
  for (size_t i = 0; i < text.size();) {
    unsigned char c = text[i++];
    if (c < 128) continue;
    unsigned cp = 0, extra = 0, min = 0;
    if (c >= 0xc2 && c <= 0xdf) {
      cp = c & 31;
      extra = 1;
      min = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      cp = c & 15;
      extra = 2;
      min = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      cp = c & 7;
      extra = 3;
      min = 0x10000;
    } else
      return false;
    if (extra > text.size() - i) return false;
    for (unsigned j = 0; j < extra; ++j) {
      auto next = static_cast<unsigned char>(text[i++]);
      if ((next & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (next & 63);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
  }
  return true;
}
bool LsParse(const std::string& text, std::vector<std::pair<std::string, std::string>>* out) {
  if (!out) return false;
  out->clear();
  if (text.size() > 4u * 1024u * 1024u || !ValidUtf8(text)) return false;
  std::vector<std::pair<std::string, std::string>> parsed;
  size_t i = 0, n = text.size();
  auto skip_ws = [&]() {
    while (i < n && (text[i] == ' ' || text[i] == '\n' || text[i] == '\t' || text[i] == '\r')) ++i;
  };
  auto parse_string = [&](std::string* str) -> bool {
    if (i >= n || text[i] != '"') return false;
    ++i;
    str->clear();
    while (i < n) {
      unsigned char c = (unsigned char)text[i++];
      if (c == '"') return true;
      if (c < 0x20) return false;
      if (c != '\\') {
        str->push_back((char)c);
        continue;
      }
      if (i >= n) return false;
      unsigned char e = (unsigned char)text[i++];
      switch (e) {
        case '"':
          str->push_back('"');
          break;
        case '\\':
          str->push_back('\\');
          break;
        case '/':
          str->push_back('/');
          break;
        case 'b':
          str->push_back('\b');
          break;
        case 'f':
          str->push_back('\f');
          break;
        case 'n':
          str->push_back('\n');
          break;
        case 'r':
          str->push_back('\r');
          break;
        case 't':
          str->push_back('\t');
          break;
        case 'u': {
          if (i + 4 > n) return false;
          unsigned cp = 0;
          for (int k = 0; k < 4; ++k) {
            char h = text[i++];
            cp <<= 4;
            if (h >= '0' && h <= '9')
              cp += (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f')
              cp += (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F')
              cp += (unsigned)(h - 'A' + 10);
            else
              return false;
          }
          if (cp >= 0xd800 && cp <= 0xdfff)
            return false;  // unsupported surrogate escapes, fail closed
          if (cp < 0x80)
            str->push_back((char)cp);
          else if (cp < 0x800) {
            str->push_back((char)(0xC0 | (cp >> 6)));
            str->push_back((char)(0x80 | (cp & 0x3F)));
          } else {
            str->push_back((char)(0xE0 | (cp >> 12)));
            str->push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            str->push_back((char)(0x80 | (cp & 0x3F)));
          }
          break;
        }
        default:
          return false;
      }
    }
    return false;
  };
  skip_ws();
  if (i >= n || text[i++] != '{') return false;
  skip_ws();
  if (i < n && text[i] == '}') {
    ++i;
    skip_ws();
    if (i != n) return false;
    *out = std::move(parsed);
    return true;
  }
  while (true) {
    skip_ws();
    std::string k, v;
    if (!parse_string(&k)) return false;
    skip_ws();
    if (i >= n || text[i++] != ':') return false;
    skip_ws();
    if (!parse_string(&v)) return false;
    for (const auto& item : parsed)
      if (item.first == k) return false;
    if (parsed.size() >= 4096) return false;
    parsed.emplace_back(std::move(k), std::move(v));
    skip_ws();
    if (i < n && text[i] == ',') {
      ++i;
      continue;
    }
    if (i < n && text[i] == '}') {
      ++i;
      skip_ws();
      if (i != n) return false;
      *out = std::move(parsed);
      return true;
    }
    return false;
  }
}

}  // namespace ultra::webrt
