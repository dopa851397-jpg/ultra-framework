// عميل HTTP/1.1 حقيقي: اتصال واحد لكل طلب (Connection: close)، بلا keep-alive.
// إعادات التوجيه ≤ max_redirects مع قاعدة 301/302/303 → GET، و 307/308 تحافظ على الدالة والجسم.
// لا كوكيز، لا بروكسي تلقائي (موثّق). TLS عبر OpenSSL مع تحقق صارم من الشهادة.
#include "ultra/net/net.hpp"
#include "transport.hpp"
#include "base64.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <algorithm>
#include <charconv>
#include <set>

namespace ultra::net {
namespace {

std::string ToLower(std::string s) {
  for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string Trim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
  return s.substr(b, e - b);
}

// حل الرابط في Location بالنسبة لرابط الطلب الحالي (RFC 7231 §7.1.2 — الممارسة الشائعة).
bool ResolveLocation(const Url& base, const std::string& location, Url* out, std::string* err) {
  const std::string loc = Trim(location);
  if (loc.empty()) {
    if (err) *err = "empty Location";
    return false;
  }
  std::string absolute;
  if (loc.compare(0, 2, "//") == 0) {
    absolute = base.scheme + ":" + loc;  // scheme-relative
  } else if (loc.find("://") != std::string::npos) {
    absolute = loc;  // مطلق
  } else if (loc.front() == '/') {
    std::string authority = base.host;
    if (base.host.find(':') != std::string::npos) authority = "[" + base.host + "]";
    const bool default_port =
        (base.scheme == "http" && base.port == 80) || (base.scheme == "https" && base.port == 443);
    if (!default_port) authority += ":" + std::to_string(base.port);
    absolute = base.scheme + "://" + authority + loc;  // path مطلق
  } else {
    // نسبي: نستبدل آخر مقطع من path
    std::string dir = base.path;
    const size_t slash = dir.rfind('/');
    dir = (slash == std::string::npos) ? std::string("/") : dir.substr(0, slash + 1);
    std::string authority = base.host;
    if (base.host.find(':') != std::string::npos) authority = "[" + base.host + "]";
    const bool default_port =
        (base.scheme == "http" && base.port == 80) || (base.scheme == "https" && base.port == 443);
    if (!default_port) authority += ":" + std::to_string(base.port);
    absolute = base.scheme + "://" + authority + dir + loc;
  }
  return ParseUrl(absolute, out, err);
}

struct RawResponse {
  uint16_t status = 0;
  std::string status_text;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
};

std::string HeaderValue(const std::vector<std::pair<std::string, std::string>>& headers,
                        const char* name_lc) {
  for (const auto& [k, v] : headers)
    if (k == name_lc) return v;
  return {};
}

// تنفيذ طلب واحد بلا إعادة توجيه. deadline شامل من المستدعي.
bool ExecuteOnce(const HttpRequest& req, const Url& url, const detail::Clock::time_point& deadline,
                 HttpResponse* out) {
  detail::Transport t;
  NetError err = NetError::kNone;
  std::string detail_msg;
  if (!detail::ConnectTransport(url, static_cast<uint32_t>(detail::RemainingMs(deadline)),
                                req.extra_ca_file, &t, &err, &detail_msg, req.policy)) {
    out->transport_ok = false;
    out->error = err;
    out->error_detail = detail_msg;
    return false;
  }

  const std::string method = HttpMethodName(req.method);
  std::string h = method + " " + url.path + " HTTP/1.1\r\n";
  std::string authority = url.host;
  const bool default_port =
      (url.scheme == "http" && url.port == 80) || (url.scheme == "https" && url.port == 443);
  if (url.host.find(':') != std::string::npos) authority = "[" + url.host + "]";
  if (!default_port) authority += ":" + std::to_string(url.port);
  h += "Host: " + authority + "\r\n";
  h += "User-Agent: UltraNet/0.1 (+https://ultra.framework)\r\n";
  if (std::none_of(req.headers.begin(), req.headers.end(),
                   [](const auto& h) { return ToLower(h.first) == "accept"; }))
    h += "Accept: */*\r\n";
  h += "Connection: close\r\n";
  bool have_content_length = false;
  bool have_auth = false;
  for (const auto& [k_raw, v] : req.headers) {
    const std::string k = ToLower(k_raw);
    if (k == "host" || k == "connection" || k == "content-length") continue;  // نعيد حسابها
    if (k == "authorization") have_auth = true;
    h += k_raw + ": " + v + "\r\n";
  }
  if (!have_auth && !url.userinfo.empty())
    h += "Authorization: Basic " + Base64Encode(url.userinfo) + "\r\n";
  if (!req.body.empty()) {
    h += "Content-Length: " + std::to_string(req.body.size()) + "\r\n";
    have_content_length = true;
  }
  (void)have_content_length;
  h += "\r\n";
  h += req.body;

  const int wrc = detail::WriteAll(&t, h.data(), h.size(), deadline);
  if (wrc == -2) {
    out->error = NetError::kTimeout;
    out->error_detail = "write timeout";
    return false;
  }
  if (wrc != 0) {
    out->error = wrc == -3 ? NetError::kPermissionDenied : NetError::kIoError;
    out->error_detail = "write failed";
    return false;
  }

  detail::SocketReader reader(&t);
  std::string head;
  if (!reader.ReadUntil(deadline, "\r\n\r\n", 64 * 1024, &head, &err, &detail_msg)) {
    out->transport_ok = false;
    out->error = err;
    out->error_detail = detail_msg;
    return false;
  }
  HttpResponse raw;
  if (!ParseResponseHead(head, &raw, &detail_msg)) {
    out->error = NetError::kHttpError;
    out->error_detail = detail_msg;
    return false;
  }
  if (raw.status < 200) {
    out->error = NetError::kHttpError;
    out->error_detail = "informational responses unsupported";
    return false;
  }

  // الجسم
  constexpr size_t kMaxBody = 64u * 1024u * 1024u;
  const std::string te = ToLower(HeaderValue(raw.headers, "transfer-encoding"));
  std::string body;
  if (req.method == HttpMethod::kHead || raw.status == 204 || raw.status == 304) {
    // لا جسم في رد HEAD — أي بايتات تلي الترويسات خطأ في الخادم؛ نتجاهلها.
    body.clear();
  } else if (te == "chunked") {
    for (;;) {
      std::string size_line;
      if (!reader.ReadUntil(deadline, "\r\n", 8 * 1024, &size_line, &err, &detail_msg)) {
        out->error = err;
        out->error_detail = detail_msg;
        return false;
      }
      // أزل \r\n ثم امتدادات chunk (;ext=…)
      size_line.erase(size_line.find_last_not_of("\r\n") + 1);
      const size_t semi = size_line.find(';');
      if (semi != std::string::npos) size_line.erase(semi);
      const std::string size_trimmed = Trim(size_line);
      uint64_t chunk_len = 0;
      auto parsed = std::from_chars(size_trimmed.data(), size_trimmed.data() + size_trimmed.size(),
                                    chunk_len, 16);
      if (size_trimmed.empty() || parsed.ec != std::errc() ||
          parsed.ptr != size_trimmed.data() + size_trimmed.size()) {
        out->error = NetError::kHttpError;
        out->error_detail = "invalid chunk size";
        return false;
      }
      if (chunk_len == 0) {
        // تخطي الـ trailers حتى سطر فارغ
        size_t trailer_bytes = 0;
        for (;;) {
          std::string trailer;
          if (!reader.ReadUntil(deadline, "\r\n", 64 * 1024, &trailer, &err, &detail_msg)) {
            out->error = err;
            out->error_detail = detail_msg;
            return false;
          }
          trailer_bytes += trailer.size();
          if (trailer_bytes > 65536) {
            out->error = NetError::kTooLarge;
            out->error_detail = "trailers exceed limit";
            return false;
          }
          if (trailer == "\r\n") break;
          auto colon = trailer.find(':');
          auto name = ToLower(trailer.substr(0, colon));
          if (colon == std::string::npos ||
              !ValidHeader(name, trailer.substr(colon + 1, trailer.size() - colon - 3)) ||
              name == "content-length" || name == "transfer-encoding" ||
              name.rfind("access-control-", 0) == 0) {
            out->error = NetError::kHttpError;
            out->error_detail = "invalid/forbidden trailer";
            return false;
          }
        }
        break;
      }
      if (chunk_len > kMaxBody - body.size()) {
        out->error = NetError::kTooLarge;
        out->error_detail = "chunked body exceeds 64MB";
        return false;
      }
      std::string chunk_data;
      if (!reader.ReadExact(deadline, chunk_len, &chunk_data, &err, &detail_msg)) {
        out->error = err;
        out->error_detail = detail_msg;
        return false;
      }
      std::string crlf;
      if (!reader.ReadExact(deadline, 2, &crlf, &err, &detail_msg) || crlf != "\r\n") {
        out->error = NetError::kHttpError;
        out->error_detail = "missing CRLF after chunk";
        return false;
      }
      body += chunk_data;
    }
  } else {
    const std::string cl = HeaderValue(raw.headers, "content-length");
    if (!cl.empty()) {
      uint64_t n = 0;
      auto parsed = std::from_chars(cl.data(), cl.data() + cl.size(), n, 10);
      if (parsed.ec != std::errc() || parsed.ptr != cl.data() + cl.size() || n > kMaxBody) {
        out->error = NetError::kTooLarge;
        out->error_detail = "bad/huge Content-Length";
        return false;
      }
      if (!reader.ReadExact(deadline, n, &body, &err, &detail_msg)) {
        out->error = err;
        out->error_detail = detail_msg;
        return false;
      }
    } else {
      if (!reader.ReadToEof(deadline, kMaxBody, &body, &err, &detail_msg)) {
        out->error = err;
        out->error_detail = detail_msg;
        return false;
      }
    }
  }

  auto final_permission = t.policy->Check(t.local_peer);
  if (final_permission != NetError::kNone) {
    out->error = final_permission;
    out->error_detail = "network revoked/cancelled";
    return false;
  }
  out->transport_ok = true;
  out->error = NetError::kNone;
  out->status = raw.status;
  out->status_text = raw.status_text;
  out->headers = std::move(raw.headers);
  out->body = std::move(body);
  return true;
}

}  // namespace

bool ResolveRedirect(const Url& base, const std::string& location, Url* out, std::string* error) {
  return ResolveLocation(base, location, out, error);
}
bool PrepareRedirect(HttpRequest* req, const Url& current, const Url& next, uint16_t status,
                     std::string* error) {
  if (!req || (next.scheme != "http" && next.scheme != "https") || !next.userinfo.empty() ||
      (current.scheme == "https" && next.scheme != "https")) {
    if (error) *error = "redirect requires HTTP(S) without userinfo or TLS downgrade";
    return false;
  }
  if (current.scheme != next.scheme || current.host != next.host || current.port != next.port) {
    req->headers.erase(std::remove_if(req->headers.begin(), req->headers.end(),
                                      [](const auto& h) {
                                        auto name = ToLower(h.first);
                                        return name == "authorization" ||
                                               name == "proxy-authorization" || name == "cookie" ||
                                               name == "cookie2";
                                      }),
                       req->headers.end());
  }
  if ((status == 303 && req->method != HttpMethod::kHead) ||
      ((status == 301 || status == 302) && req->method != HttpMethod::kGet &&
       req->method != HttpMethod::kHead)) {
    req->method = HttpMethod::kGet;
    req->body.clear();
    req->headers.erase(std::remove_if(req->headers.begin(), req->headers.end(),
                                      [](const auto& h) {
                                        auto n = ToLower(h.first);
                                        return n == "content-type" || n == "content-encoding" ||
                                               n == "content-language" || n == "content-location";
                                      }),
                       req->headers.end());
  }
  req->url = next.raw;
  return true;
}

HttpResponse ExecuteRequest(const HttpRequest& req_in) {
  HttpResponse out;
  HttpRequest req = req_in;
  auto authorization = req.policy ? req.policy->Check() : NetError::kPermissionDenied;
  if (authorization != NetError::kNone) {
    out.error = authorization;
    out.error_detail = "network denied/cancelled";
    return out;
  }
  size_t header_bytes = 0;
  if (req.headers.size() > 256 || req.body.size() > 64u * 1024u * 1024u || req.max_redirects > 20 ||
      std::string(HttpMethodName(req.method)) == "INVALID") {
    out.error = NetError::kTooLarge;
    out.error_detail = "request limits/method";
    return out;
  }
  for (const auto& h : req.headers) {
    auto name = ToLower(h.first);
    header_bytes += h.first.size() + h.second.size() + 4;
    if (!ValidHeader(h.first, h.second) || name == "transfer-encoding" || name == "trailer" ||
        name == "upgrade" || header_bytes > 65536) {
      out.error = NetError::kHttpError;
      out.error_detail = "invalid/forbidden request headers";
      return out;
    }
  }
  Url current;
  std::string err;
  if (!ParseUrl(req.url, &current, &err)) {
    out.error = NetError::kInvalidUrl;
    out.error_detail = err;
    return out;
  }
  if (current.scheme != "http" && current.scheme != "https") {
    out.error = NetError::kInvalidUrl;
    out.error_detail = "only http/https are supported by ExecuteRequest";
    return out;
  }
  const auto deadline = detail::Clock::now() + std::chrono::milliseconds(req.timeout_ms);
  uint32_t redirect_count = 0;
  for (;;) {
    out = HttpResponse{};
    out.final_url = current.raw;
    out.redirects = redirect_count;
    if (!ExecuteOnce(req, current, deadline, &out)) {
      out.redirects = redirect_count;
      return out;
    }
    out.final_url = current.raw;
    out.redirects = redirect_count;
    const uint16_t s = out.status;
    const bool is_redirect = (s == 301 || s == 302 || s == 303 || s == 307 || s == 308);
    const std::string location = HeaderValue(out.headers, "location");
    if (!req.follow_redirects || !is_redirect || location.empty()) return out;
    if (redirect_count >= req.max_redirects) {
      out.transport_ok = false;
      out.error = NetError::kRedirectLoop;
      out.error_detail = "too many redirects (" + std::to_string(redirect_count) + ")";
      return out;
    }
    Url next;
    if (!ResolveLocation(current, location, &next, &err)) {
      out.transport_ok = false;
      out.error = NetError::kHttpError;
      out.error_detail = "bad Location header: " + err;
      return out;
    }
    if (!PrepareRedirect(&req, current, next, s, &err)) {
      out.transport_ok = false;
      out.error = NetError::kHttpError;
      out.error_detail = err;
      return out;
    }
    current = std::move(next);
    ++redirect_count;
  }
}

}  // namespace ultra::net
