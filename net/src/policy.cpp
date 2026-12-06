#include "ultra/net/net.hpp"
#include <arpa/inet.h>
#include <cstring>
namespace ultra::net {
NetError NetworkPolicy::Check(bool local) const {
  try {
    if (cancelled && cancelled()) return NetError::kCancelled;
  } catch (...) {
    return NetError::kCancelled;
  }
  if (!permissions.IsGranted(Permission::kNetwork) ||
      (local && !permissions.IsGranted(Permission::kLocalNetwork)))
    return NetError::kPermissionDenied;
  for (auto p : required)
    if (!permissions.IsGranted(p)) return NetError::kPermissionDenied;
  return NetError::kNone;
}
bool IsLocalAddress(const std::string& ip) {
  in_addr v4{};
  in6_addr v6{};
  if (inet_pton(AF_INET, ip.c_str(), &v4) == 1) {
    auto n = ntohl(v4.s_addr);
    unsigned a = n >> 24, b = (n >> 16) & 255;
    return a == 0 || a == 10 || a == 127 || (a == 100 && b >= 64 && b <= 127) ||
           (a == 169 && b == 254) || (a == 172 && b >= 16 && b <= 31) ||
           (a == 192 && (b == 168 || b == 0 || b == 2)) ||
           (a == 198 && (b == 18 || b == 19 || b == 51)) || (a == 203 && b == 0) || a >= 224;
  }
  if (inet_pton(AF_INET6, ip.c_str(), &v6) == 1) {
    const unsigned char* p = v6.s6_addr;
    if (IN6_IS_ADDR_V4MAPPED(&v6)) {
      char buf[INET_ADDRSTRLEN]{};
      inet_ntop(AF_INET, p + 12, buf, sizeof buf);
      return IsLocalAddress(buf);
    }
    // Only globally routed unicast is public. Block transition/tunneling prefixes
    // that could encode restricted IPv4 peers (6to4, Teredo), documentation ranges.
    if ((p[0] & 0xe0) != 0x20) return true;
    if (p[0] == 0x20 && p[1] == 0x02) return true;
    if (p[0] == 0x20 && p[1] == 0x01 &&
        ((p[2] == 0 && p[3] == 0) || (p[2] == 0x0d && p[3] == 0xb8)))
      return true;
    return false;
  }
  return true;
}
}  // namespace ultra::net
