// ultra::webrt — أدوات HTTP/Cookie/CORS/Storage المشتركة (تُدرج في webrt.cpp مرة واحدة).
// مفصولة لأجل القراءة والتدقيق؛ تُبنى ضمن libwebrt_ultra (انظر ultra.ub.json).
#include "webrt_net_helpers.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace ultra::webrt {

struct FetchHeader { std::string name; std::string value; };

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
std::vector<std::string> HeaderGetAll(const std::vector<std::pair<std::string, std::string>>& headers,
                                      const std::string& name_ci) {
  std::vector<std::string> out;
  const std::string want = Lower(name_ci);
  for (const auto& h : headers)
    if (Lower(h.first) == want) out.push_back(Trim(h.second));
  return out;
}

// ---------------- Cookie jar ----------------
static std::string PathOf(const std::string& url) {
  ultra::net::Url u; std::string err;
  if (!ultra::net::ParseUrl(url, &u, &err)) return "/";
  std::string p = u.path.empty() ? "/" : u.path;
  const size_t q = p.find('?'); if (q != std::string::npos) p = p.substr(0, q);
  if (p.empty()) p = "/";
  return p;
}
static std::string HostOf(const std::string& url) {
  ultra::net::Url u; std::string err;
  if (!ultra::net::ParseUrl(url, &u, &err)) return {};
  return Lower(u.host);
}
static bool IsHttps(const std::string& url) {
  ultra::net::Url u; std::string err;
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
  for (const std::string& line : set_cookie_lines) {
    // name=value [; Attr=...]*
    std::string name, value;
    size_t semi = line.find(';');
    std::string nv = Trim(semi == std::string::npos ? line : line.substr(0, semi));
    size_t eq = nv.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    name = Trim(nv.substr(0, eq));
    value = Trim(nv.substr(eq + 1));
    if (name.empty()) continue;
    WebrtCookie ck;
    ck.name = name; ck.value = value; ck.host = host;
    ck.path = DefaultCookiePath(req_path);
    bool max_age_seen = false; long max_age = -1;
    size_t pos = semi == std::string::npos ? std::string::npos : semi + 1;
    while (pos != std::string::npos && pos < line.size()) {
      size_t next = line.find(';', pos);
      std::string attr = Trim(line.substr(pos, next == std::string::npos ? std::string::npos : next - pos));
      pos = (next == std::string::npos) ? next : next + 1;
      if (attr.empty()) continue;
      size_t aeq = attr.find('=');
      std::string an = Lower(Trim(aeq == std::string::npos ? attr : attr.substr(0, aeq)));
      std::string av = (aeq == std::string::npos) ? std::string() : Trim(attr.substr(aeq + 1));
      if (an == "path" && !av.empty()) ck.path = av;
      else if (an == "secure") ck.secure = true;
      else if (an == "httponly") ck.http_only = true;
      else if (an == "max-age") { max_age_seen = true; max_age = std::atol(av.c_str()); }
    }
    // حذف: قيمة فارغة أو Max-Age <= 0
    if (value.empty() || (max_age_seen && max_age <= 0)) {
      jar.erase(std::remove_if(jar.begin(), jar.end(), [&](const WebrtCookie& c) {
        return c.host == host && c.name == name && c.path == ck.path;
      }), jar.end());
      continue;
    }
    // استبدال بنفس host+name+path
    bool replaced = false;
    for (auto& c : jar) {
      if (c.host == host && c.name == name && c.path == ck.path) { c = ck; replaced = true; break; }
    }
    if (!replaced) jar.push_back(std::move(ck));
  }
}

std::string BuildCookieHeader(const std::vector<WebrtCookie>& jar, const std::string& url) {
  const std::string host = HostOf(url);
  if (host.empty()) return {};
  const std::string req_path = PathOf(url);
  const bool https = IsHttps(url);
  std::string out;
  for (const auto& c : jar) {
    if (c.host != host || !CookiePathMatches(c.path, req_path)) continue;
    if (c.secure && !https) continue;
    if (!out.empty()) out += "; ";
    out += c.name + "=" + c.value;
  }
  return out;
}

// ---------------- CORS ----------------
static bool CorsSimpleMethod(ultra::net::HttpMethod m) {
  return m == ultra::net::HttpMethod::kGet || m == ultra::net::HttpMethod::kHead ||
         m == ultra::net::HttpMethod::kPost;
}
static bool CorsSimpleHeaderName(const std::string& lname) {
  return lname == "accept" || lname == "accept-language" || lname == "content-language";
}
// safelisted content-type (غير متوافق ⇒ يتطلب preflight)
static bool CorsSimpleContentType(const std::string& v) {
  std::string l = Lower(Trim(v));
  const size_t semi = l.find(';'); if (semi != std::string::npos) l = Trim(l.substr(0, semi));
  return l == "application/x-www-form-urlencoded" || l == "multipart/form-data" || l == "text/plain";
}
// هل الطلب "simple" (لا يحتاج preflight)؟
bool CorsIsSimpleRequest(ultra::net::HttpMethod m,
                         const std::vector<std::pair<std::string, std::string>>& headers) {
  if (!CorsSimpleMethod(m)) return false;
  for (const auto& h : headers) {
    const std::string l = Lower(h.first);
    if (CorsSimpleHeaderName(l)) continue;
    if (l == "origin") continue;   // Origin يضبطها وكيل المستخدم — مسموحة ضمنيًا دائمًا
    if (l == "content-type" && CorsSimpleContentType(h.second)) continue;
    return false;
  }
  return true;
}
std::string CorsNonSimpleHeadersCsv(const std::vector<std::pair<std::string, std::string>>& headers) {
  std::string out;
  for (const auto& h : headers) {
    const std::string l = Lower(h.first);
    if (CorsSimpleHeaderName(l)) continue;
    if (l == "origin") continue;   // Origin يضبطها وكيل المستخدم — مسموحة ضمنيًا دائمًا
    if (l == "content-type" && CorsSimpleContentType(h.second)) continue;
    if (!out.empty()) out += ",";
    out += l;
  }
  return out;
}
// ACAO مسموح؟ origin هو أصل التطبيق (مثل "null")؛ "*" مسموح دائمًا (بلا credentials)
bool CorsOriginAllowed(const std::string& app_origin, const std::string& acao, bool with_credentials) {
  const std::string l = Lower(Trim(acao));
  if (l.empty()) return false;
  if (!with_credentials && l == "*") return true;
  return l == Lower(Trim(app_origin));   // يجب أن يطابق تمامًا مع credentials
}
// تقييم تفويض preflight بالكامل
CorsPreflightResult CorsCheckPreflight(const std::string& app_origin, ultra::net::HttpMethod m,
                                       const std::string& non_simple_headers_csv,
                                       const ultra::net::HttpResponse& r, bool with_credentials) {
  if (r.error != ultra::net::NetError::kNone || !r.transport_ok)
    return {false, "preflight network/transport failure"};
  if (r.status < 200 || r.status >= 300) return {false, "preflight HTTP " + std::to_string(r.status)};
  const std::string acao = HeaderGet(r.headers, "access-control-allow-origin");
  // with credentials: ACAO يجب أن يطابق الأصل تمامًا (لا "*")؛ بدونه: "*" مقبول
  if (!CorsOriginAllowed(app_origin, acao, with_credentials))
    return {false, "preflight ACAO mismatch"};
  const std::string acam = Lower(HeaderGet(r.headers, "access-control-allow-methods"));
  const std::string want_m = Lower(ultra::net::HttpMethodName(m));
  bool m_ok = acam.find('*') != std::string::npos;
  if (!m_ok) {
    size_t pos = 0;
    while (pos <= acam.size() && !m_ok) {
      size_t comma = acam.find(',', pos);
      std::string tok = Trim(acam.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
      if (tok == want_m) m_ok = true;
      if (comma == std::string::npos) break;
      pos = comma + 1;
    }
  }
  if (!m_ok) return {false, "preflight ACAM does not cover method"};
  const std::string acah = Lower(HeaderGet(r.headers, "access-control-allow-headers"));
  if (!non_simple_headers_csv.empty()) {
    bool all_ok = (acah.find('*') != std::string::npos);
    if (!all_ok) {
      all_ok = true;   // نفترض النجاح حتى يثبت العكس (فحص كل ترويسة مطلوبة)
      std::istringstream ss(non_simple_headers_csv);
      std::string want_h;
      while (all_ok && std::getline(ss, want_h, ',')) {
        const std::string w = Lower(Trim(want_h));
        bool found = false;
        size_t pos = 0;
        while (pos <= acah.size() && !found) {
          size_t comma = acah.find(',', pos);
          std::string tok = Trim(acah.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
          if (tok == w) found = true;
          if (comma == std::string::npos) break;
          pos = comma + 1;
        }
        if (!found) all_ok = false;
      }
    }
    if (!all_ok) return {false, "preflight ACAH does not cover headers"};
  }
  return {true, {}};
}

// ترويسات الاستجابة المرئية لـ JS: البسيطة + expose-headers؛ set-cookie لا يظهر أبدًا
std::vector<std::pair<std::string, std::string>> FilterResponseHeadersForJs(
    const std::vector<std::pair<std::string, std::string>>& headers, bool with_credentials) {
  auto is_simple_resp = [](const std::string& l) {
    return l == "cache-control" || l == "content-language" || l == "content-length" ||
           l == "content-type" || l == "expires" || l == "last-modified" || l == "pragma";
  };
  const std::string expose = Lower(HeaderGet(headers, "access-control-expose-headers"));
  auto exposed = [&](const std::string& l) {
    if (expose.empty()) return false;
    if (!with_credentials && expose.find('*') != std::string::npos) return true;
    size_t pos = 0;
    while (pos <= expose.size()) {
      size_t comma = expose.find(',', pos);
      std::string tok = Trim(expose.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
      if (tok == l) return true;
      if (comma == std::string::npos) break;
      pos = comma + 1;
    }
    return false;
  };
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& h : headers) {
    const std::string l = Lower(h.first);
    if (l == "set-cookie") continue;               // لا يُكشف أبدًا
    if (is_simple_resp(l) || exposed(l))
      out.push_back({l, h.second});
  }
  return out;
}

// ---------------- localStorage persistence (flat JSON string map) ----------------
static void JsonEscapeAppend(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
        else out += (char)c;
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
bool LsParse(const std::string& text, std::vector<std::pair<std::string, std::string>>* out) {
  out->clear();
  size_t i = 0, n = text.size();
  auto skip_ws = [&]() { while (i < n && (text[i] == ' ' || text[i] == '\n' || text[i] == '\t' || text[i] == '\r')) ++i; };
  auto parse_string = [&](std::string* str) -> bool {
    if (i >= n || text[i] != '"') return false;
    ++i;
    str->clear();
    while (i < n) {
      unsigned char c = (unsigned char)text[i++];
      if (c == '"') return true;
      if (c != '\\') { str->push_back((char)c); continue; }
      if (i >= n) return false;
      unsigned char e = (unsigned char)text[i++];
      switch (e) {
        case '"': str->push_back('"'); break;
        case '\\': str->push_back('\\'); break;
        case '/': str->push_back('/'); break;
        case 'b': str->push_back('\b'); break;
        case 'f': str->push_back('\f'); break;
        case 'n': str->push_back('\n'); break;
        case 'r': str->push_back('\r'); break;
        case 't': str->push_back('\t'); break;
        case 'u': {
          if (i + 4 > n) return false;
          unsigned cp = 0;
          for (int k = 0; k < 4; ++k) {
            char h = text[i++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp += (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') cp += (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') cp += (unsigned)(h - 'A' + 10);
            else return false;
          }
          if (cp < 0x80) str->push_back((char)cp);
          else if (cp < 0x800) { str->push_back((char)(0xC0 | (cp >> 6))); str->push_back((char)(0x80 | (cp & 0x3F))); }
          else { str->push_back((char)(0xE0 | (cp >> 12))); str->push_back((char)(0x80 | ((cp >> 6) & 0x3F))); str->push_back((char)(0x80 | (cp & 0x3F))); }
          break;
        }
        default: return false;
      }
    }
    return false;
  };
  skip_ws();
  if (i >= n || text[i++] != '{') return false;
  skip_ws();
  if (i < n && text[i] == '}') { ++i; skip_ws(); return i == n; }
  while (true) {
    skip_ws();
    std::string k, v;
    if (!parse_string(&k)) return false;
    skip_ws();
    if (i >= n || text[i++] != ':') return false;
    skip_ws();
    if (!parse_string(&v)) return false;
    out->emplace_back(std::move(k), std::move(v));
    skip_ws();
    if (i < n && text[i] == ',') { ++i; continue; }
    if (i < n && text[i] == '}') { ++i; skip_ws(); return i == n; }
    return false;
  }
}

}  // namespace ultra::webrt
