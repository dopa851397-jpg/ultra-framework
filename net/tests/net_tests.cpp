// اختبارات ultra::net — مقابل خادم fixture محلي (HTTP/HTTPS/WS/WSS على 127.0.0.1 بمنافذ عشوائية).
// لا تعتمد على الإنترنت ولا على خوادم خارجية. فشل openssl/python3/fixture ⇒ SKIP صريح مع عدّاد،
// لكن أي فشل داخل مسار خادم يعمل = FAIL حقيقي.
#include "../include/ultra/net/net.hpp"
#include "../../core/include/ultra/log.hpp"

#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <poll.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace ultra::net;

static int g_fail = 0, g_checks = 0, g_skips = 0;
#define CHECK(cond, name)                                                     \
  do {                                                                        \
    ++g_checks;                                                               \
    if (!(cond)) { ++g_fail; std::fprintf(stderr, "FAIL [%d]: %s\n", __LINE__, name); } \
  } while (0)

struct Fixture {
  pid_t pid = -1;
  int http_port = 0, https_port = 0, ws_port = 0, wss_port = 0, https_wrong_port = 0;
  std::string ca_pem, wrong_pem, dir;
  ~Fixture() {
    if (pid > 0) {
      ::kill(pid, SIGKILL);
      ::waitpid(pid, nullptr, 0);
    }
  }
};

static bool FileExists(const std::string& p) {
  struct stat st{};
  return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static std::string FindFixtureScript() {
  const char* env = std::getenv("ULTRA_NET_FIXTURE");
  if (env && FileExists(env)) return env;
  const char* candidates[] = {
      "net/tests/fixtures/local_servers.py",
      "fixtures/local_servers.py",
      __FILE__,  // يُحوَّل أدناه إلى المسار النسبي للسكربت
  };
  for (const char* c : candidates) {
    std::string p = c;
    if (p == __FILE__) {
      const size_t slash = p.find_last_of('/');
      p = (slash == std::string::npos ? p : p.substr(0, slash)) + "/fixtures/local_servers.py";
    }
    if (FileExists(p)) return p;
  }
  return {};
}

static bool StartFixture(Fixture* fx) {
  const std::string script = FindFixtureScript();
  if (script.empty()) {
    std::fprintf(stderr, "SKIP: fixture script not found\n");
    return false;
  }
  char tmpl[] = "/tmp/ultra-net-test-XXXXXX";
  const char* d = ::mkdtemp(tmpl);
  if (!d) return false;
  fx->dir = d;

  int pipefd[2] = {-1, -1};
  if (::pipe(pipefd) != 0) return false;
  const pid_t pid = ::fork();
  if (pid == 0) {
    ::close(pipefd[0]);
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::execlp("python3", "python3", script.c_str(), d, static_cast<char*>(nullptr));
    _exit(127);
  }
  ::close(pipefd[1]);
  fx->pid = pid;
  // اقرأ PORTS من stdout (مهلة 15 ثانية)
  std::string line;
  char ch = 0;
  for (int i = 0; i < 15 * 100 && line.find('\n') == std::string::npos; ++i) {
    pollfd pfd{pipefd[0], POLLIN, 0};
    const int rc = ::poll(&pfd, 1, 100);
    if (rc > 0) {
      const ssize_t n = ::read(pipefd[0], &ch, 1);
      if (n <= 0) break;
      line += ch;
    }
  }
  ::close(pipefd[0]);
  if (line.find("PORTS ") != 0) {
    std::fprintf(stderr, "SKIP: fixture did not report PORTS (got: %.200s)\n", line.c_str());
    return false;
  }
  // PORTS http=N https=N ws=N wss=N ca=PATH wrong=PATH
  const char* p = line.c_str() + 6;
  int http = 0, https = 0, ws = 0, wss = 0;
  char ca[1024] = {}, wrong[1024] = {};
  int httpsw = 0;
  if (std::sscanf(p, "http=%d https=%d ws=%d wss=%d httpsw=%d ca=%1023s wrong=%1023s", &http,
                  &https, &ws, &wss, &httpsw, ca, wrong) != 7) {
    std::fprintf(stderr, "SKIP: fixture PORTS parse failed: %.200s\n", line.c_str());
    return false;
  }
  fx->http_port = http;
  fx->https_port = https;
  fx->ws_port = ws;
  fx->wss_port = wss;
  fx->https_wrong_port = httpsw;
  fx->ca_pem = ca;
  fx->wrong_pem = wrong;
  return true;
}

static std::string UrlOf(const Fixture& fx, const char* scheme) {
  if (std::strcmp(scheme, "http") == 0) return "http://127.0.0.1:" + std::to_string(fx.http_port);
  if (std::strcmp(scheme, "https") == 0) return "https://localhost:" + std::to_string(fx.https_port);
  if (std::strcmp(scheme, "ws") == 0) return "ws://127.0.0.1:" + std::to_string(fx.ws_port);
  return "wss://localhost:" + std::to_string(fx.wss_port);
}

// منفذ مغلق حتميًا: اربط 0 ثم أغلق — يصبح غير مستخدم غالبًا (نافذة سباق ضئيلة مقبولة في CI)
static uint16_t UnusedPort() {
  const int s = ::socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) { ::close(s); return 1; }
  socklen_t len = sizeof(addr);
  ::getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
  const uint16_t port = ntohs(addr.sin_port);
  ::close(s);
  return port;
}

int main() {
  auto network=std::make_shared<NetworkPolicy>();
  network->permissions.Grant(ultra::Permission::kNetwork);
  network->permissions.Grant(ultra::Permission::kLocalNetwork);
  Fixture fx;
  if (!StartFixture(&fx)) {
    std::fprintf(stderr, "net_tests: SKIP — fixture unavailable; 0 checks run, nothing verified\n");
    return 77;  // UBuild records SKIP, never PASS, when no fixture ran.
  }
  const std::string base_http = UrlOf(fx, "http");
  const std::string base_https = UrlOf(fx, "https");
  const std::string base_ws = UrlOf(fx, "ws");
  const std::string base_wss = UrlOf(fx, "wss");

  // ===== DNS (محلل النظام) =====
  {
    const DnsResult r = ResolveHost("localhost",network);
    CHECK(r.ok, "dns: localhost resolves");
    bool found_v4 = false;
    for (const auto& a : r.addresses) if (a == "127.0.0.1") found_v4 = true;
    CHECK(found_v4, "dns: localhost -> 127.0.0.1 present");
  }
  {
    const DnsResult r = ResolveHost("ultra-no-such-host-zz9.invalid",network);
    CHECK(!r.ok, "dns: .invalid NXDOMAIN rejected (RFC 2606)");
  }

  // ===== تحليل URL =====
  {
    Url u; std::string err;
    CHECK(ParseUrl("http://example.com/path?q=1#frag", &u, &err), "url: basic parse");
    CHECK(u.scheme == "http" && u.host == "example.com" && u.port == 80, "url: scheme/host/default port");
    CHECK(u.path == "/path?q=1", "url: path includes query, fragment stripped");
    CHECK(u.fragment == "frag", "url: fragment captured but not sent");

    CHECK(ParseUrl("https://user:pass@[::1]:8443/x", &u, &err), "url: ipv6 + userinfo + port");
    CHECK(u.host == "::1" && u.port == 8443 && u.userinfo == "user:pass", "url: ipv6 host/port/userinfo");

    CHECK(ParseUrl("http://127.0.0.1:8080/", &u, &err), "url: ipv4 explicit port");
    CHECK(u.port == 8080, "url: explicit port kept");

    CHECK(!ParseUrl("ftp://example.com/", &u, &err), "url: unsupported scheme rejected");
    CHECK(!ParseUrl("http://", &u, &err), "url: empty host rejected");
    CHECK(!ParseUrl("http://example.com:99999/", &u, &err), "url: port out of range rejected");
    CHECK(!ParseUrl("not-a-url", &u, &err), "url: missing scheme rejected");
    CHECK(!ParseUrl("http://exa mple.com/", &u, &err), "url: space in host rejected");
  }

  // ===== HTTP أساسي =====
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/get"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok, "http: GET transport ok");
    CHECK(r.status == 200, "http: GET 200");
    CHECK(r.body == "hello-ultra-http", "http: body exact");
  }
  {
    HttpRequest req; req.policy=network; req.method = HttpMethod::kHead; req.url = base_http + "/get"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200 && r.body.empty(), "http: HEAD 200, empty body");
  }
  {
    HttpRequest req; req.policy=network; req.method = HttpMethod::kPost; req.url = base_http + "/echo";
    req.body = "payload-\x01\x02\x03-bytes";
    req.headers = {{"Content-Type", "application/octet-stream"}};
    req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200, "http: POST ok");
    CHECK(r.body.find("body=payload-\x01\x02\x03-bytes") != std::string::npos, "http: POST body roundtrip incl. binary bytes");
    CHECK(r.body.find("content-type=application/octet-stream") != std::string::npos, "http: content-type echoed");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/status/404"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 404, "http: 404 status surfaced (not transport error)");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/big"; req.timeout_ms = 10000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.body.size() == 1024 * 1024, "http: 1MB content-length body exact");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/chunked"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.body == "chunk-onechunk-twochunk-three", "http: chunked transfer decoded");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/headers";
    req.headers = {{"X-Ultra-Test", "yes"}};
    req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.body.find("host=127.0.0.1:" + std::to_string(fx.http_port)) != std::string::npos,
          "http: Host header correct");
  }

  // ===== إعادات التوجيه =====
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/redirect"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200 && r.body == "hello-ultra-http", "http: 302 followed");
    CHECK(r.redirects == 1, "http: redirect count = 1");
    CHECK(r.final_url.find("/get") != std::string::npos, "http: final_url after redirect");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/redirect-chain"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200, "http: redirect chain resolved");
    CHECK(r.redirects == 2, "http: chain redirect count = 2");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/redirect-loop"; req.timeout_ms = 10000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(!r.transport_ok && r.error == NetError::kRedirectLoop, "http: redirect loop rejected after cap");
  }

  // Redirect credentials are origin-bound (scheme + normalized host + port).
  // These are disposable test sentinels, not real credentials.
  for (const char* kind : {"same", "host", "port", "tls"}) {
    HttpRequest req; req.policy=network; req.url = base_http + "/redirect-auth-" + kind;
    req.timeout_ms = 5000; req.extra_ca_file = fx.ca_pem;
    req.headers = {{"aUtHoRiZaTiOn", "test-auth"}, {"Cookie", "test-cookie=1"},
                   {"Cookie2", "test-cookie2=1"}, {"Proxy-Authorization", "test-proxy"},
                   {"X-Probe", "kept"}};
    const auto r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200, "redirect credential test reaches actual peer");
    const bool same = std::strcmp(kind, "same") == 0;
    const std::string expected = same
        ? "authorization=test-auth\ncookie=test-cookie=1\ncookie2=test-cookie2=1\nproxy-authorization=test-proxy\nx-probe=kept\n"
        : "authorization=\ncookie=\ncookie2=\nproxy-authorization=\nx-probe=kept\n";
    CHECK(r.body == expected, same ? "same-origin redirect keeps explicit credentials"
                                  : "cross-origin redirect strips credentials, retains non-sensitive headers");
  }
  for (const char* kind : {"userinfo", "scheme"}) {
    HttpRequest req; req.policy=network; req.url = base_http + "/redirect-auth-" + kind; req.timeout_ms = 5000;
    const auto r = ExecuteRequest(req);
    CHECK(!r.transport_ok && r.error == NetError::kHttpError,
          "redirect cannot inject userinfo or switch out of HTTP(S)");
  }

  // ===== الأخطاء/المهلات =====
  {
    HttpRequest req; req.policy=network; req.url = base_http + "/slow"; req.timeout_ms = 800;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(!r.transport_ok && r.error == NetError::kTimeout, "http: slow endpoint -> Timeout");
  }
  {
    HttpRequest req; req.policy=network; req.url = "http://127.0.0.1:" + std::to_string(UnusedPort()) + "/"; req.timeout_ms = 2000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(!r.transport_ok && r.error == NetError::kConnectError, "http: connection refused");
  }

  // ===== HTTPS + التحقق من الشهادة =====
  {
    HttpRequest req; req.policy=network; req.url = base_https + "/get"; req.timeout_ms = 5000;
    req.extra_ca_file = fx.ca_pem;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(r.transport_ok && r.status == 200, "https: GET with test CA verifies (chain real)");
  }
  {
    HttpRequest req; req.policy=network; req.url = base_https + "/get"; req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);  // ثقة النظام فقط — لا تعرف CA الاختبار
    CHECK(!r.transport_ok && r.error == NetError::kCertVerifyError,
          "https: self-signed test CA rejected by system store");
  }
  {
    // الخادم #2 يقدّم شهادة CN/SAN=wrong.example.com موقّعة من نفس CA — السلسلة صالحة لكن اسم المضيف لا يطابق
    HttpRequest req; req.policy=network;
    req.url = "https://localhost:" + std::to_string(fx.https_wrong_port) + "/get";
    req.extra_ca_file = fx.ca_pem;
    req.timeout_ms = 5000;
    const HttpResponse r = ExecuteRequest(req);
    CHECK(!r.transport_ok && r.error == NetError::kCertVerifyError,
          "https: hostname mismatch rejected by SSL_set1_host verification");
  }

  // ===== WebSocket ws:// =====
  {
    WebSocket ws;
    std::string err;
    const std::string url = base_ws + "/echo";
    CHECK(ws.Connect(url, 5000, &err, "", network), "ws: handshake ok");
    CHECK(ws.IsOpen(), "ws: IsOpen after connect");
    CHECK(ws.SendText("hello-ws", &err), "ws: send text");
    WsMessage msg;
    CHECK(ws.Recv(5000, &msg, &err), "ws: recv ok");
    CHECK(msg.opcode == WsOpcode::kText && msg.payload == "hello-ws", "ws: echo exact");
    // التجزئة: أرسل "fragment" → الخادم يرد رسالتين (FIN=0 ثم continuation)
    CHECK(ws.SendText("fragment", &err), "ws: send fragment-trigger");
    CHECK(ws.Recv(5000, &msg, &err), "ws: recv fragmented");
    CHECK(msg.payload == "frag-ment", "ws: fragmented message reassembled");
    // ثنائي
    std::string bin;
    for (int i = 0; i < 256; ++i) bin.push_back(static_cast<char>(i));
    CHECK(ws.SendBinary(bin, &err), "ws: send binary");
    CHECK(ws.Recv(5000, &msg, &err), "ws: recv binary");
    CHECK(msg.opcode == WsOpcode::kBinary && msg.payload == bin, "ws: binary echo byte-exact");
    ws.Close();
    CHECK(!ws.IsOpen(), "ws: closed");
  }
  {
    WebSocket ws;
    std::string err;
    CHECK(!ws.Connect(base_ws + "/bad", 5000, &err, "", network), "ws: non-101 handshake rejected");
    CHECK(err.find("handshake") != std::string::npos, "ws: handshake error surfaced");
  }

  // ===== WebSocket wss:// =====
  {
    WebSocket ws;
    std::string err;
    CHECK(ws.Connect(base_wss + "/echo", 5000, &err, fx.ca_pem, network), "wss: handshake with test CA ok");
    CHECK(ws.SendText("secure-echo", &err), "wss: send text");
    WsMessage msg;
    CHECK(ws.Recv(5000, &msg, &err), "wss: recv");
    CHECK(msg.payload == "secure-echo", "wss: echo over TLS");
    ws.Close();
  }
  {
    WebSocket ws;
    std::string err;
    CHECK(!ws.Connect(base_wss + "/echo", 5000, &err, "", network), "wss: default store rejects test CA");
    CHECK(err.find("CertVerifyError") != std::string::npos, "wss: cert error surfaced");
  }

  std::fprintf(stderr, "net_tests: %d check(s), %d failure(s), %d skip(s)\n", g_checks, g_fail, g_skips);
  return g_fail == 0 ? 0 : 1;
}
