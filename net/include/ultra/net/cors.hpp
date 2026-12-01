// Deliberately bounded HTTP(S) origin/Fetch subset, not a browser implementation.
#pragma once
#include "ultra/net/net.hpp"
namespace ultra::net {
struct Origin {
  std::string scheme, host;
  uint16_t port = 0;
  bool opaque = false;
  std::string Serialize() const;
  bool Same(const Origin& other) const;
  static bool Parse(const std::string& serialized, Origin* out, bool allow_opaque = false);
  static bool FromUrl(const Url& url, Origin* out);
};
enum class Credentials : uint8_t { Omit, SameOrigin, Include };
using Headers = std::vector<std::pair<std::string, std::string>>;
bool ValidateFetchHeaders(const Headers& headers);  // caller-authored headers, before DNS/I/O
std::string CorsUnsafeHeaders(const Headers& headers);
bool CorsSimpleRequest(HttpMethod method, const Headers& headers);
bool CorsAllowOrigin(const std::string& origin, const std::string& value, bool credentials);
bool CorsResponseAllowed(const std::string& origin, const HttpResponse& response, bool credentials,
                         std::string* error);
bool CorsPreflightAllowed(const std::string& origin, HttpMethod method,
                          const std::string& unsafe_headers, const HttpResponse& response,
                          bool credentials, std::string* error);
Headers CorsVisibleHeaders(const Headers& headers, bool credentials, bool same_origin = false);
struct CorsStats {
  uint64_t preflights = 0, cache_hits = 0;
  size_t cache_entries = 0;
};
class CorsClient {
 public:
  explicit CorsClient(const std::string& origin = "null", bool allow_opaque_origin = false);
  ~CorsClient();
  // cookie is supplied ONLY by the native host's jar, never by script headers.
  HttpResponse Fetch(HttpRequest request, Credentials credentials = Credentials::SameOrigin,
                     const std::string& cookie = "");
  CorsStats Stats() const;
  bool SameOrigin(const std::string& url) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace ultra::net
