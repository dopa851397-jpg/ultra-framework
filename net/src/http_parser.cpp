#include "ultra/net/net.hpp"
#include <algorithm>
#include <set>
namespace ultra::net {
namespace {
std::string Lower(std::string s) {
  for (auto& c : s)
    if (c >= 'A' && c <= 'Z') c += 32;
  return s;
}
std::string Trim(std::string s) {
  auto a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
}  // namespace
bool ValidHeader(const std::string& name, const std::string& value) {
  if (name.empty() || name.size() > 256 || value.size() > 16384) return false;
  for (unsigned char c : name)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
          std::string("!#$%&'*+-.^_`|~").find(char(c)) != std::string::npos))
      return false;
  for (unsigned char c : value)
    if ((c < 32 && c != '\t') || c == 127) return false;
  return true;
}
bool ParseResponseHead(const std::string& bytes, HttpResponse* out, std::string* error) {
  auto fail = [&](const char* e) {
    if (error) *error = e;
    return false;
  };
  if (!out) return fail("null output");
  *out = HttpResponse{};
  if (bytes.size() > 65536 || bytes.size() < 16 ||
      bytes.compare(bytes.size() - 4, 4, "\r\n\r\n") != 0)
    return fail("invalid/oversized response head");
  auto end = bytes.find("\r\n");
  auto status = bytes.substr(0, end);
  if (status.size() < 12 ||
      (status.compare(0, 9, "HTTP/1.1 ") && status.compare(0, 9, "HTTP/1.0 ")) || status[9] < '1' ||
      status[9] > '5' || status[10] < '0' || status[10] > '9' || status[11] < '0' ||
      status[11] > '9' || (status.size() > 12 && status[12] != ' '))
    return fail("invalid HTTP/1 status");
  if (!ValidHeader("status", status)) return fail("control byte in status");
  HttpResponse parsed;
  parsed.status = (status[9] - '0') * 100 + (status[10] - '0') * 10 + status[11] - '0';
  parsed.status_text = status.size() > 12 ? status.substr(13) : "";
  std::set<std::string> singles;
  size_t pos = end + 2;
  while (pos < bytes.size() - 2) {
    end = bytes.find("\r\n", pos);
    if (end == std::string::npos || end == pos) return fail("unexpected head delimiter");
    auto line = bytes.substr(pos, end - pos);
    pos = end + 2;
    auto colon = line.find(':');
    if (colon == std::string::npos || !ValidHeader(line.substr(0, colon), line.substr(colon + 1)))
      return fail("invalid header");
    auto name = Lower(line.substr(0, colon)), value = Trim(line.substr(colon + 1));
    bool single = name == "content-length" || name == "transfer-encoding" || name == "location" ||
                  name == "sec-websocket-accept" || name.rfind("access-control-", 0) == 0;
    if (single && !singles.insert(name).second) return fail("duplicate security/framing header");
    if (name == "content-length" &&
        (value.empty() || value.find_first_not_of("0123456789") != std::string::npos))
      return fail("invalid content length");
    if (name == "transfer-encoding" && Lower(value) != "chunked")
      return fail("unsupported transfer encoding");
    parsed.headers.emplace_back(name, value);
    if (parsed.headers.size() > 256) return fail("too many headers");
  }
  if (singles.count("content-length") && singles.count("transfer-encoding"))
    return fail("conflicting response framing");
  *out = std::move(parsed);
  if (error) error->clear();
  return true;
}
}  // namespace ultra::net
