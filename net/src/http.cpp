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
  if (loc.empty()) { if (err) *err = "empty Location"; return false; }
  std::string absolute;
  if (loc.compare(0, 2, "//") == 0) {
    absolute = base.scheme + ":" + loc;            // scheme-relative
  } else if (loc.find("://") != std::string::npos) {
    absolute = loc;                                 // مطلق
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
  for (const auto& [k, v] : headers) if (k == name_lc) return v;
  return {};
}

// تنفيذ طلب واحد بلا إعادة توجيه. deadline شامل من المستدعي.
bool ExecuteOnce(const HttpRequest& req, const Url& url,
                 const detail::Clock::time_point& deadline,
                 HttpResponse* out) {
  detail::Transport t;
  NetError err = NetError::kNone;
  std::string detail_msg;
  if (!detail::ConnectTransport(url, static_cast<uint32_t>(detail::RemainingMs(deadline)),
                                req.extra_ca_file, &t, &err, &detail_msg)) {
    out->transport_ok = false;
    out->error = err;
    out->error_detail = detail_msg;
    return false;
  }

  // رفض CR/LF في أسماء/قيم الترويسات — لا حقن ترويسات أبدًا (فحص قبل الكتابة على السلك)
  for (const auto& [k, v] : req.headers) {
    for (char c : k)
      if (c == '\r' || c == '\n') { out->error = NetError::kInvalidUrl; out->error_detail = "header name contains CR/LF"; return false; }
    for (char c : v)
      if (c == '\r' || c == '\n') { out->error = NetError::kInvalidUrl; out->error_detail = "header value contains CR/LF"; return false; }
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
    out->error = NetError::kIoError;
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
  // تحليل سطر الحالة
  const size_t line_end = head.find("\r\n");
  const std::string status_line = head.substr(0, line_end);
  RawResponse raw;
  {
    const size_t sp1 = status_line.find(' ');
    if (sp1 == std::string::npos) {
      out->error = NetError::kHttpError; out->error_detail = "bad status line: " + status_line;
      return false;
    }
    const long code = std::strtol(status_line.c_str() + sp1 + 1, nullptr, 10);
    if (code < 100 || code > 599) {
      out->error = NetError::kHttpError; out->error_detail = "status out of range: " + status_line;
      return false;
    }
    raw.status = static_cast<uint16_t>(code);
    const size_t sp2 = status_line.find(' ', sp1 + 1);
    raw.status_text = (sp2 == std::string::npos) ? std::string() : Trim(status_line.substr(sp2 + 1));
  }
  // تحليل الترويسات
  size_t pos = line_end + 2;
  const size_t head_end = head.size();
  while (pos < head_end) {
    const size_t eol = head.find("\r\n", pos);
    const size_t stop = (eol == std::string::npos) ? head_end : eol;
    const std::string line = head.substr(pos, stop - pos);
    pos = (eol == std::string::npos) ? head_end : eol + 2;
    if (line.empty()) break;
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;  // سطر ترويسة فاسد — يُتجاهل (صريحًا، وليس إسقاطًا صامتًا للطلب)
    raw.headers.emplace_back(ToLower(Trim(line.substr(0, colon))), Trim(line.substr(colon + 1)));
  }

  // الجسم
  constexpr size_t kMaxBody = 64u * 1024u * 1024u;
  const std::string te = ToLower(HeaderValue(raw.headers, "transfer-encoding"));
  std::string body;
  if (req.method == HttpMethod::kHead) {
    // لا جسم في رد HEAD — أي بايتات تلي الترويسات خطأ في الخادم؛ نتجاهلها.
    body.clear();
  } else if (te.find("chunked") != std::string::npos) {
    for (;;) {
      std::string size_line;
      if (!reader.ReadUntil(deadline, "\r\n", 8 * 1024, &size_line, &err, &detail_msg)) {
        out->error = err; out->error_detail = detail_msg; return false;
      }
      // أزل \r\n ثم امتدادات chunk (;ext=…)
      size_line.erase(size_line.find_last_not_of("\r\n") + 1);
      const size_t semi = size_line.find(';');
      if (semi != std::string::npos) size_line.erase(semi);
      const std::string size_trimmed = Trim(size_line);
      char* endp = nullptr;
      const unsigned long chunk_len = std::strtoul(size_trimmed.c_str(), &endp, 16);
      if (endp == size_trimmed.c_str() || *endp != '\0') {
        out->error = NetError::kHttpError; out->error_detail = "bad chunk size line";
        return false;
      }
      if (chunk_len == 0) {
        // تخطي الـ trailers حتى سطر فارغ
        for (;;) {
          std::string trailer;
          if (!reader.ReadUntil(deadline, "\r\n", 64 * 1024, &trailer, &err, &detail_msg)) {
            out->error = err; out->error_detail = detail_msg; return false;
          }
          if (trailer == "\r\n") break;
        }
        break;
      }
      if (body.size() + chunk_len > kMaxBody) {
        out->error = NetError::kTooLarge; out->error_detail = "chunked body exceeds 64MB";
        return false;
      }
      std::string chunk_data;
      if (!reader.ReadExact(deadline, chunk_len, &chunk_data, &err, &detail_msg)) {
        out->error = err; out->error_detail = detail_msg; return false;
      }
      std::string crlf;
      if (!reader.ReadExact(deadline, 2, &crlf, &err, &detail_msg) || crlf != "\r\n") {
        out->error = NetError::kHttpError; out->error_detail = "missing CRLF after chunk";
        return false;
      }
      body += chunk_data;
    }
  } else {
    const std::string cl = HeaderValue(raw.headers, "content-length");
    if (!cl.empty()) {
      char* endp = nullptr;
      const unsigned long n = std::strtoul(cl.c_str(), &endp, 10);
      if (endp == cl.c_str() || *endp != '\0' || n > kMaxBody) {
        out->error = NetError::kTooLarge; out->error_detail = "bad/huge Content-Length";
        return false;
      }
      if (!reader.ReadExact(deadline, n, &body, &err, &detail_msg)) {
        out->error = err; out->error_detail = detail_msg; return false;
      }
    } else {
      if (!reader.ReadToEof(deadline, kMaxBody, &body, &err, &detail_msg)) {
        out->error = err; out->error_detail = detail_msg; return false;
      }
    }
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

HttpResponse ExecuteRequest(const HttpRequest& req_in) {
  HttpResponse out;
  HttpRequest req = req_in;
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
    const bool is_redirect =
        (s == 301 || s == 302 || s == 303 || s == 307 || s == 308);
    const std::string location = HeaderValue(out.headers, "location");
    if (!is_redirect || location.empty()) return out;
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
    // A redirect is not authority to introduce URL credentials or another protocol.
    // ParseUrl also accepts ws/wss for WebSocket, but this is an HTTP client.
    if ((next.scheme != "http" && next.scheme != "https") || !next.userinfo.empty()) {
      out.transport_ok = false;
      out.error = NetError::kHttpError;
      out.error_detail = "redirect requires HTTP(S) without userinfo";
      return out;
    }
    // Origin includes the port and scheme, not just the hostname. ParseUrl has
    // normalized scheme/host and resolved default ports. Never forward an
    // application's credentials to a different origin, even on a local redirect.
    if (current.scheme != next.scheme || current.host != next.host || current.port != next.port) {
      req.headers.erase(std::remove_if(req.headers.begin(), req.headers.end(),
          [](const auto& header) {
            const auto name = ToLower(header.first);
            return name == "authorization" || name == "proxy-authorization" ||
                   name == "cookie" || name == "cookie2";
          }), req.headers.end());
    }
    // 303 → GET دائمًا؛ 301/302 تُحوِّل أي شيء إلا GET/HEAD إلى GET (ممارسة متصفحات شائعة)؛
    // 307/308 تحافظ على الدالة والجسم.
    if (s == 303 || ((s == 301 || s == 302) && req.method != HttpMethod::kGet &&
                     req.method != HttpMethod::kHead)) {
      req.method = HttpMethod::kGet;
      req.body.clear();
      req.headers.erase(std::remove_if(req.headers.begin(), req.headers.end(),
                                       [](const auto& h) {
                                         const std::string k = ToLower(h.first);
                                         return k == "content-type";
                                       }),
                        req.headers.end());
    }
    current = std::move(next);
    ++redirect_count;
  }
}

}  // namespace ultra::net
