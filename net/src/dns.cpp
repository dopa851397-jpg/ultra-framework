// DNS حقيقي عبر محلل النظام (getaddrinfo) — Ultra لا تفرض خادم DNS ولا تلتف على /etc/nsswitch.conf.
#include "ultra/net/net.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <cstring>

namespace ultra::net {

DnsResult ResolveHost(const std::string& hostname, std::shared_ptr<const NetworkPolicy> policy) {
  DnsResult out;
  if (!policy || policy->Check() != NetError::kNone) {
    out.error = "network denied/cancelled";
    return out;
  }
  if (hostname.empty() || hostname.size() > 253 || hostname.find('\0') != std::string::npos) {
    out.error = "invalid hostname";
    return out;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  // بدون AI_ADDRCONFIG: داخل حاويات CI قد لا يوجد عنوان غير loopback فيفشل الاستعلام بلا سبب حقيقي
  hints.ai_flags = 0;
  addrinfo* res = nullptr;
  const int rc = ::getaddrinfo(hostname.c_str(), nullptr, &hints, &res);
  if (rc != 0) {
    out.error = ::gai_strerror(rc);
    return out;
  }
  for (addrinfo* it = res; it != nullptr; it = it->ai_next) {
    char buf[INET6_ADDRSTRLEN] = {};
    if (it->ai_family == AF_INET) {
      if (::inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(it->ai_addr)->sin_addr, buf,
                      sizeof(buf)))
        if (policy->Check(IsLocalAddress(buf)) == NetError::kNone) out.addresses.emplace_back(buf);
    } else if (it->ai_family == AF_INET6) {
      if (::inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6*>(it->ai_addr)->sin6_addr, buf,
                      sizeof(buf)))
        if (policy->Check(IsLocalAddress(buf)) == NetError::kNone) out.addresses.emplace_back(buf);
    }
  }
  ::freeaddrinfo(res);
  if (out.addresses.empty()) {
    out.error = "resolved to zero addresses";
    return out;
  }
  // إزالة التكرار مع الحفاظ على الترتيب
  std::string prev;
  std::vector<std::string> unique;
  for (const auto& a : out.addresses) {
    if (unique.empty() || unique.back() != a) {
      bool dup = false;
      for (const auto& u : unique)
        if (u == a) {
          dup = true;
          break;
        }
      if (!dup) unique.push_back(a);
    }
  }
  out.addresses.swap(unique);
  out.ok = true;
  return out;
}

const char* NetErrorName(NetError e) {
  switch (e) {
    case NetError::kNone:
      return "None";
    case NetError::kInvalidUrl:
      return "InvalidUrl";
    case NetError::kDnsError:
      return "DnsError";
    case NetError::kConnectError:
      return "ConnectError";
    case NetError::kTlsError:
      return "TlsError";
    case NetError::kCertVerifyError:
      return "CertVerifyError";
    case NetError::kTimeout:
      return "Timeout";
    case NetError::kHttpError:
      return "HttpError";
    case NetError::kTooLarge:
      return "TooLarge";
    case NetError::kIoError:
      return "IoError";
    case NetError::kRedirectLoop:
      return "RedirectLoop";
    case NetError::kPermissionDenied:
      return "PermissionDenied";
    case NetError::kCancelled:
      return "Cancelled";
    case NetError::kCors:
      return "Cors";
  }
  return "Unknown";
}

}  // namespace ultra::net
