#include "ultra/net/cors.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
namespace ultra::net {
namespace {
std::string Lower(std::string s) {
  for (auto& c : s)
    if (c >= 'A' && c <= 'Z') c += 32;
  return s;
}
std::string Trim(const std::string& s) {
  auto a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string Header(const Headers& h, const std::string& name) {
  std::string result;
  bool seen = false;
  for (auto& x : h)
    if (Lower(x.first) == name) {
      if (seen) return {};
      seen = true;
      result = Trim(x.second);
    }
  return result;
}
bool Tokens(const std::string& s, std::set<std::string>* out, bool lower = false) {
  out->clear();
  if (s.empty()) return true;
  size_t p = 0;
  for (;;) {
    auto end = s.find(',', p);
    auto token = Trim(s.substr(p, end == std::string::npos ? end : end - p));
    if (!ValidHeader(token, "")) return false;
    out->insert(lower ? Lower(token) : token);
    if (end == std::string::npos) return true;
    p = end + 1;
  }
}
bool SimpleMethod(HttpMethod m) {
  return m == HttpMethod::kGet || m == HttpMethod::kHead || m == HttpMethod::kPost;
}
bool UnsafeByte(unsigned char c) {
  return (c < 32 && c != 9) || c == 127 ||
         std::string("\"():<>?@[\\]{}").find(char(c)) != std::string::npos;
}
bool SimpleHeader(const std::string& name, const std::string& value) {
  if (value.size() > 128) return false;
  auto n = Lower(name);
  if (n == "accept") {
    for (unsigned char c : value)
      if (UnsafeByte(c)) return false;
    return true;
  }
  if (n == "accept-language" || n == "content-language") {
    for (unsigned char c : value)
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            std::string(" *,-.;=").find(char(c)) != std::string::npos))
        return false;
    return true;
  }
  if (n != "content-type") return false;
  for (unsigned char c : value)
    if (UnsafeByte(c)) return false;
  auto type = Lower(Trim(value.substr(0, value.find(';'))));
  return type == "application/x-www-form-urlencoded" || type == "multipart/form-data" ||
         type == "text/plain";
}
bool Fail(std::string* out, const char* msg) {
  if (out) *out = msg;
  return false;
}
HttpResponse Failure(NetError e, const std::string& detail, const std::string& url = "") {
  HttpResponse r;
  r.error = e;
  r.error_detail = detail;
  r.final_url = url;
  return r;
}
}  // namespace
std::string Origin::Serialize() const {
  if (opaque) return "null";
  auto h = host.find(':') != std::string::npos ? "[" + host + "]" : host;
  bool default_port = (scheme == "https" && port == 443) || (scheme == "http" && port == 80);
  return scheme + "://" + h + (default_port ? "" : ":" + std::to_string(port));
}
bool Origin::Same(const Origin& o) const {
  return !opaque && !o.opaque && scheme == o.scheme && host == o.host && port == o.port;
}
bool Origin::FromUrl(const Url& u, Origin* out) {
  if (!out || (u.scheme != "http" && u.scheme != "https")) return false;
  *out = {u.scheme, u.host, u.port, false};
  return true;
}
bool Origin::Parse(const std::string& text, Origin* out, bool allow_opaque) {
  if (!out) return false;
  *out = Origin{};
  if (text == "null") {
    if (!allow_opaque) return false;
    out->opaque = true;
    return true;
  }
  const auto sep = text.find("://");
  if (sep == std::string::npos || text.find_first_of("/?#@", sep + 3) != std::string::npos)
    return false;
  Url url;
  std::string error;
  if (!ParseUrl(text, &url, &error) || !url.userinfo.empty() || !FromUrl(url, out)) return false;
  return true;
}
bool ValidateFetchHeaders(const Headers& headers) {
  if (headers.size() > 256) return false;
  size_t bytes = 0;
  std::set<std::string> seen;
  for (auto& h : headers) {
    auto n = Lower(h.first);
    bytes += n.size() + h.second.size() + 4;
    if (!ValidHeader(h.first, h.second) || !seen.insert(n).second || bytes > 65536) return false;
    if (n == "origin" || n == "host" || n == "cookie" || n == "cookie2" || n == "connection" ||
        n == "content-length" || n == "transfer-encoding" || n == "trailer" || n == "upgrade" ||
        n == "expect" || n == "te" || n == "referer" || n == "accept-encoding" ||
        n == "user-agent" || n.rfind("proxy-", 0) == 0 || n.rfind("sec-", 0) == 0 ||
        n.rfind("access-control-", 0) == 0)
      return false;
  }
  return true;
}
std::string CorsUnsafeHeaders(const Headers& headers) {
  std::set<std::string> unsafe;
  for (auto& h : headers) {
    auto n = Lower(h.first);
    if (n == "origin" || n == "cookie") continue;
    if (!SimpleHeader(n, h.second)) unsafe.insert(n);
  }
  std::string out;
  for (auto& n : unsafe) {
    if (!out.empty()) out += ',';
    out += n;
  }
  return out;
}
bool CorsSimpleRequest(HttpMethod method, const Headers& headers) {
  return SimpleMethod(method) && CorsUnsafeHeaders(headers).empty();
}
bool CorsAllowOrigin(const std::string& origin, const std::string& value, bool credentials) {
  Origin o;
  if (!Origin::Parse(origin, &o, true) || origin != o.Serialize()) return false;
  auto v = Trim(value);
  if (v == "*") return !credentials;
  return v == origin;  // header match is byte-exact, never case-folded or substring
}
bool CorsResponseAllowed(const std::string& origin, const HttpResponse& response, bool credentials,
                         std::string* error) {
  if (!response.transport_ok || response.error != NetError::kNone)
    return Fail(error, "CORS transport failure");
  if (!CorsAllowOrigin(origin, Header(response.headers, "access-control-allow-origin"),
                       credentials))
    return Fail(error, "CORS origin mismatch");
  if (credentials && Header(response.headers, "access-control-allow-credentials") != "true")
    return Fail(error, "CORS credentials not allowed");
  return true;
}
bool CorsPreflightAllowed(const std::string& origin, HttpMethod method, const std::string& names,
                          const HttpResponse& r, bool credentials, std::string* error) {
  if (!CorsResponseAllowed(origin, r, credentials, error)) return false;
  if (r.status < 200 || r.status >= 300) return Fail(error, "preflight status not successful");
  std::set<std::string> methods, headers, required;
  if (!Tokens(Header(r.headers, "access-control-allow-methods"), &methods) ||
      !Tokens(Header(r.headers, "access-control-allow-headers"), &headers, true) ||
      !Tokens(names, &required, true))
    return Fail(error, "malformed preflight tokens");
  if (!SimpleMethod(method) && !methods.count(HttpMethodName(method)) &&
      !(methods.count("*") && !credentials))
    return Fail(error, "method not allowed");
  for (auto& h : required)
    if (!headers.count(h) && !(headers.count("*") && !credentials && h != "authorization"))
      return Fail(error, "header not allowed");
  return true;
}
Headers CorsVisibleHeaders(const Headers& headers, bool credentials, bool same) {
  std::set<std::string> expose;
  bool valid = Tokens(Header(headers, "access-control-expose-headers"), &expose, true);
  Headers result;
  for (auto& h : headers) {
    auto n = Lower(h.first);
    if (n == "set-cookie" || n == "set-cookie2") continue;
    bool simple = n == "cache-control" || n == "content-language" || n == "content-length" ||
                  n == "content-type" || n == "expires" || n == "last-modified" || n == "pragma";
    if (same || simple || (valid && (expose.count(n) || (!credentials && expose.count("*")))))
      result.emplace_back(n, h.second);
  }
  return result;
}
struct CorsClient::Impl {
  Origin origin;
  bool valid = false;
  mutable std::mutex mu;
  using Clock = std::chrono::steady_clock;
  std::map<std::string, Clock::time_point> cache;
  CorsStats stats;
};
CorsClient::CorsClient(const std::string& origin, bool opaque) : impl_(std::make_unique<Impl>()) {
  impl_->valid = Origin::Parse(origin, &impl_->origin, opaque);
}
CorsClient::~CorsClient() = default;
bool CorsClient::SameOrigin(const std::string& url) const {
  Url u;
  Origin o;
  std::string e;
  return impl_->valid && ParseUrl(url, &u, &e) && Origin::FromUrl(u, &o) && impl_->origin.Same(o);
}
CorsStats CorsClient::Stats() const {
  std::lock_guard<std::mutex> lock(impl_->mu);
  auto s = impl_->stats;
  s.cache_entries = impl_->cache.size();
  return s;
}
HttpResponse CorsClient::Fetch(HttpRequest req, Credentials credentials,
                               const std::string& cookie) {
  if (!impl_->valid)
    return Failure(NetError::kCors, "invalid or disallowed opaque application origin");
  if (credentials != Credentials::Omit && credentials != Credentials::SameOrigin &&
      credentials != Credentials::Include)
    return Failure(NetError::kCors, "invalid credentials mode");
  if (!ValidateFetchHeaders(req.headers))
    return Failure(NetError::kCors, "invalid/forbidden author headers");
  auto initial = req.policy ? req.policy->Check() : NetError::kPermissionDenied;
  if (initial != NetError::kNone) return Failure(initial, "network denied/cancelled");
  if (!cookie.empty() &&
      (!ValidHeader("Cookie", cookie) || !req.policy->permissions.IsGranted(Permission::kCookies)))
    return Failure(NetError::kPermissionDenied, "cookies denied/invalid");
  Url current;
  std::string error;
  if (!ParseUrl(req.url, &current, &error) || !current.userinfo.empty() ||
      (current.scheme != "http" && current.scheme != "https"))
    return Failure(NetError::kInvalidUrl, "Fetch requires HTTP(S) without URL credentials");
  auto deadline = Impl::Clock::now() + std::chrono::milliseconds(req.timeout_ms);
  auto origin = impl_->origin.Serialize();
  uint32_t redirects = 0, max_redirects = std::min<uint32_t>(req.max_redirects, 20);
  const bool first_same = SameOrigin(req.url);
  if (!cookie.empty() && (credentials == Credentials::Include ||
                          (credentials == Credentials::SameOrigin && first_same))) {
    req.headers.emplace_back("Cookie", cookie);
    auto guarded = std::make_shared<NetworkPolicy>(*req.policy);
    guarded->required.push_back(Permission::kCookies);
    req.policy = std::move(guarded);
  }
  req.follow_redirects = false;
  for (;;) {
    auto authorization = req.policy->Check();
    if (authorization != NetError::kNone)
      return Failure(authorization, "network revoked/cancelled", req.url);
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Impl::Clock::now())
                    .count();
    if (left <= 0) return Failure(NetError::kTimeout, "Fetch deadline exhausted", req.url);
    req.timeout_ms = static_cast<uint32_t>(left);
    Origin target;
    Origin::FromUrl(current, &target);
    bool same = impl_->origin.Same(target);
    bool with_credentials =
        credentials == Credentials::Include || (credentials == Credentials::SameOrigin && same);
    auto unsafe = CorsUnsafeHeaders(req.headers);
    if (!same && !CorsSimpleRequest(req.method, req.headers)) {
      std::string key = origin + "\n" + req.url + "\n" + HttpMethodName(req.method) + "\n" +
                        unsafe + "\n" + (with_credentials ? "include" : "omit") + "\n" +
                        std::to_string(req.policy->permissions.Identity().instance) + ":" +
                        std::to_string(req.policy->permissions.Revision());
      bool cached = false;
      {
        std::lock_guard<std::mutex> lock(impl_->mu);
        auto now = Impl::Clock::now();
        for (auto it = impl_->cache.begin(); it != impl_->cache.end();)
          if (it->second <= now)
            it = impl_->cache.erase(it);
          else
            ++it;
        cached = impl_->cache.count(key);
        if (cached)
          ++impl_->stats.cache_hits;
        else
          ++impl_->stats.preflights;
      }
      if (!cached) {
        HttpRequest pre;
        pre.policy = req.policy;
        pre.method = HttpMethod::kOptions;
        pre.url = req.url;
        pre.timeout_ms = req.timeout_ms;
        pre.follow_redirects = false;
        pre.extra_ca_file = req.extra_ca_file;
        pre.headers = {{"Origin", origin},
                       {"Access-Control-Request-Method", HttpMethodName(req.method)}};
        if (!unsafe.empty()) pre.headers.emplace_back("Access-Control-Request-Headers", unsafe);
        auto result = ExecuteRequest(pre);
        if (result.error != NetError::kNone) return result;
        if (!CorsPreflightAllowed(origin, req.method, unsafe, result, with_credentials, &error))
          return Failure(NetError::kCors, error, req.url);
        uint64_t age = 5;
        auto text = Header(result.headers, "access-control-max-age");
        if (!text.empty()) {
          auto parse = std::from_chars(text.data(), text.data() + text.size(), age);
          if (parse.ec != std::errc() || parse.ptr != text.data() + text.size()) age = 0;
        }
        std::string vary_values;
        for (const auto& h : result.headers)
          if (Lower(h.first) == "vary") {
            if (!vary_values.empty()) vary_values += ',';
            vary_values += h.second;
          }
        std::set<std::string> vary;
        if (!Tokens(vary_values, &vary, true) || vary.count("*")) age = 0;
        if (age) {
          std::lock_guard<std::mutex> lock(impl_->mu);
          if (impl_->cache.size() >= 128) impl_->cache.erase(impl_->cache.begin());
          impl_->cache[key] =
              Impl::Clock::now() + std::chrono::seconds(std::min<uint64_t>(age, 600));
        }
      }
    }
    // Origin is generated afresh at every hop, never forwarded from script input.
    HttpRequest wire = req;
    wire.headers.emplace_back("Origin", origin);
    left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Impl::Clock::now())
               .count();
    if (left <= 0) return Failure(NetError::kTimeout, "Fetch deadline exhausted", req.url);
    wire.timeout_ms = static_cast<uint32_t>(left);
    auto result = ExecuteRequest(wire);
    result.redirects = redirects;
    if (result.error != NetError::kNone) return result;
    if (!same && !CorsResponseAllowed(origin, result, with_credentials, &error))
      return Failure(NetError::kCors, error, req.url);
    auto s = result.status;
    auto location = Header(result.headers, "location");
    bool redir = s == 301 || s == 302 || s == 303 || s == 307 || s == 308;
    if (!redir || location.empty()) return result;
    if (redirects >= max_redirects)
      return Failure(NetError::kRedirectLoop, "redirect limit", req.url);
    Url next;
    if (!ResolveRedirect(current, location, &next, &error) ||
        !PrepareRedirect(&req, current, next, s, &error))
      return Failure(NetError::kHttpError, error, req.url);
    if (current.scheme == "https" && next.scheme != "https")
      return Failure(NetError::kCors, "HTTPS downgrade rejected", req.url);
    current = std::move(next);
    ++redirects;
  }
}
}  // namespace ultra::net
