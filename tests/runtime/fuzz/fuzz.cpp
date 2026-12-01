// Deterministic mutation/property fuzzing. No claim of coverage-guided exploration.
#include "ultra/net/cors.hpp"
#include "ultra/resource_manager.hpp"
#include "ultra/runtime_abi.h"
#include "webrt_net_helpers.hpp"
#include <random>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <cstring>
using namespace ultra;
using namespace ultra::net;
#define REQUIRE(x)                                                                            \
  do {                                                                                        \
    if (!(x)) {                                                                               \
      std::fprintf(stderr, "FUZZ invariant line %d, iteration %u, seed 0x504832\n", __LINE__, \
                   iteration);                                                                \
      std::abort();                                                                           \
    }                                                                                         \
  } while (0)
int main(int argc, char** argv) {
  unsigned iterations = 100000;
  if (argc > 1) iterations = static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10));
  std::mt19937 rng(0x504832);
  PermissionPolicy policy;
  ResourceManager resources(4096);
  std::vector<std::string> corpus = {"http://example.com/a?b#c",
                                     "https://[::1]:443/",
                                     "https://app.test",
                                     "null",
                                     "http://127.1/",
                                     "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n",
                                     "HTTP/1.1 200 OK\r\nAccess-Control-Allow-Origin: *\r\n\r\n",
                                     "{\"a\":\"b\"}",
                                     "{\"a\":\"\\u0041\"}",
                                     "{\"a\":\"\\ud800\"}",
                                     "{\"a\":\"x\",\"a\":\"y\"}",
                                     "../x",
                                     "safe/path",
                                     "network",
                                     "camera",
                                     "filesystem-read"};
  unsigned url_hits = 0, origin_hits = 0, head_hits = 0, storage_hits = 0;
  for (unsigned iteration = 0; iteration < iterations; ++iteration) {
    std::string data = corpus[rng() % corpus.size()];
    unsigned mutations = rng() % 9;
    for (unsigned j = 0; j < mutations; ++j) {
      size_t pos = rng() % (data.size() + 1);
      switch (rng() % 4) {
        case 0:
          data.insert(data.begin() + pos, static_cast<char>(rng() % 256));
          break;
        case 1:
          if (pos < data.size()) data.erase(pos, 1);
          break;
        case 2:
          if (pos < data.size()) data[pos] = static_cast<char>(rng() % 256);
          break;
        default:
          if (data.size() < 4096) data += data;
      }
    }
    Url u;
    std::string error;
    if (ParseUrl(data, &u, &error)) {
      ++url_hits;
      REQUIRE(u.port != 0 && !u.host.empty());
      Url again;
      REQUIRE(ParseUrl(u.raw, &again, &error) && again.host == u.host && again.port == u.port);
      Origin from;
      if (Origin::FromUrl(u, &from)) {
        Origin round;
        REQUIRE(Origin::Parse(from.Serialize(), &round) && round.Same(from));
      }
    }
    Origin origin;
    if (Origin::Parse(data, &origin, true)) {
      ++origin_hits;
      Origin round;
      REQUIRE(Origin::Parse(origin.Serialize(), &round, true) &&
              origin.Serialize() == round.Serialize());
    }
    HttpResponse response;
    if (ParseResponseHead(data, &response, &error)) {
      ++head_hits;
      REQUIRE(response.status >= 100 && response.status <= 599);
      for (const auto& h : response.headers) REQUIRE(ValidHeader(h.first, h.second));
    }
    auto split = data.find(':');
    std::string key = data.substr(0, split),
                value = split == std::string::npos ? "" : data.substr(split + 1);
    (void)ValidateFetchHeaders({{key, value}});
    (void)CorsAllowOrigin("https://app.test", data, (iteration & 1) != 0);
    (void)CorsVisibleHeaders({{"access-control-expose-headers", data}, {"x-private", "x"}},
                             (iteration & 1) != 0);
    response.transport_ok = true;
    response.status = 204;
    response.headers = {{"access-control-allow-origin", "https://app.test"},
                        {"access-control-allow-methods", data},
                        {"access-control-allow-headers", data}};
    (void)CorsPreflightAllowed("https://app.test", HttpMethod::kPut, "authorization,x-probe",
                               response, (iteration & 1) != 0, &error);
    Permission parsed;
    if (ParsePermission(data, &parsed)) REQUIRE(data == PermissionName(parsed));
    auto p = static_cast<Permission>(rng() % 256);
    auto decision = policy.Grant(p);
    REQUIRE(policy.IsGranted(p) == (decision == PermissionDecision::kGranted));
    policy.Deny(p);
    REQUIRE(!policy.IsGranted(p));
    if (FileService::ValidPath(data)) {
      REQUIRE(data.front() != '/' && data.find('\0') == std::string::npos);
    }
    auto registered = resources.Register(data, {1, 2, 3}, static_cast<ResourceKind>(rng() % 256));
    if (registered.ok) {
      auto lease = resources.Get(registered.id);
      REQUIRE(lease && lease->bytes.size() == 3);
      REQUIRE(resources.Release(registered.id));
      REQUIRE(!resources.Get(registered.id));
    }
    std::vector<std::pair<std::string, std::string>> items = {{"must-clear", "on-failure"}};
    if (ultra::webrt::LsParse(data, &items)) {
      ++storage_hits;
      std::vector<std::pair<std::string, std::string>> round;
      REQUIRE(ultra::webrt::LsParse(ultra::webrt::LsSerialize(items), &round) && items == round);
    } else
      REQUIRE(items.empty());
    uint64_t invalid = (uint64_t(rng()) << 32) | rng();
    REQUIRE(ultra_runtime_request_stop(invalid) == ULTRA_INVALID_HANDLE);
  }
  std::printf(
      "runtime_fuzz_tests: seed=0x504832 iterations=%u, URL=%u origin=%u HTTP-head=%u storage=%u "
      "accepted, no invariant failures\n",
      iterations, url_hits, origin_hits, head_hits, storage_hits);
  return 0;
}
