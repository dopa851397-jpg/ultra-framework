// ultra::webrt — إعلانات أدوات HTTP/Cookie/CORS/Storage الداخلية (تنفيذ في webrt_net_helpers.cpp).
#pragma once
#include "../../net/include/ultra/net/net.hpp"
#include <string>
#include <utility>
#include <vector>

namespace ultra::webrt {

std::string HeaderGet(const std::vector<std::pair<std::string, std::string>>& headers,
                      const std::string& name_ci);
std::vector<std::string> HeaderGetAll(
    const std::vector<std::pair<std::string, std::string>>& headers, const std::string& name_ci);

// Cookie jar (ذاكرة جلسة؛ لا شيء يُكتب على القرص إلا بتخزين JSON اختياري منفصل)
struct WebrtCookie {
  std::string name, value, host, path;
  bool secure = false, http_only = false;
  uint64_t expires_ms = 0;
};
void StoreCookies(std::vector<WebrtCookie>& jar, const std::string& url,
                  const std::vector<std::string>& set_cookie_lines);
std::string BuildCookieHeader(const std::vector<WebrtCookie>& jar, const std::string& url);

// CORS
bool CorsIsSimpleRequest(ultra::net::HttpMethod m,
                         const std::vector<std::pair<std::string, std::string>>& headers);
std::string CorsNonSimpleHeadersCsv(
    const std::vector<std::pair<std::string, std::string>>& headers);
bool CorsOriginAllowed(const std::string& app_origin, const std::string& acao,
                       bool with_credentials);
struct CorsPreflightResult {
  bool ok;
  std::string reason;
};
CorsPreflightResult CorsCheckPreflight(const std::string& app_origin, ultra::net::HttpMethod m,
                                       const std::string& non_simple_headers_csv,
                                       const ultra::net::HttpResponse& r, bool with_credentials);
std::vector<std::pair<std::string, std::string>> FilterResponseHeadersForJs(
    const std::vector<std::pair<std::string, std::string>>& headers, bool with_credentials);

// localStorage persistence (flat JSON string→string map)
std::string LsSerialize(const std::vector<std::pair<std::string, std::string>>& items);
bool LsParse(const std::string& text, std::vector<std::pair<std::string, std::string>>* out);

}  // namespace ultra::webrt
